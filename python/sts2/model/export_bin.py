"""
Export trained PyTorch E2Ev3EntityTransformer checkpoint (.pt) into flat little-endian
binary weight file (magic "STSN", version=25 or version=26) for native C++20 AVX2/AVX-VNNI
inference (`cpp/include/sts2/infer/net_infer.hpp` / `libsts2_infer.so` / `sts2_mcts.dll`).

Supports:
  - STSN v25: all E2E v3 presets (`v3_d256`, `v3_d384`, `v3_d512`, `tiny`, `baseline_ad256`, `v2ad_priv256`)
  - STSN v26: all E2E v4.0 Unified Foundation presets (`v4_tiny`, `v4_135m`, `v4_280m`) with:
      * Full lossless entity sequence (`T <= 136`: +48 deck tokens +40 relic tokens)
      * Per-head QK-Norm (RMSNorm on Q & K)
      * Multi-layer Joint Candidate Decoder (`CandidateJointDecoderBlock`: Masked SA + Board CA + SwiGLU)
      * `allow_cross_class` & `map_dag_v32` live-inference metadata flags
      * Optional pre-quantized per-channel INT8 block storage (`--dtype int8`) reducing `v4_135m`
        on-disk `.bin` from ~552 MB -> ~168 MB while remaining bit-exact to runtime `PackedLinearI8`!

Inference-only lossless slimming (Strict No-S/L):
  - Drops training-only `priv_enc.*` and `aux_hp_head.*` (unused when `has_priv=0`).
  - Slices `v_win_head.0.weight`, `v_mile_head.0.weight`, `v_combat_head.0.weight` to their
    first `2 * d_model` columns (mathematically bit-exact to `has_priv=0`!).

Format overview:
  1. Magic (4B = "STSN")
  2. Base Header (25x u32 + 4x f32):
     u32[24]: [version (25 or 26), d_model, n_heads, n_layers, d_ff, d_sem,
               global_f, global_tokens, pooled_slots, max_active, token_f, relic_bits,
               max_deck_bag, max_relic_bag, max_powers, max_enemies, power_vocab,
               max_cands, cand_f, entity_vocab, token_type_vocab, cand_sem_vocab,
               mile_bins, combat_bins]
     u32[1]:  flags bitmask:
               bit0 = use_power_attach
               bit1 = use_boss_preview
               bit2 = use_pile_split
               bit3 = use_conseq_1ply
               bit4 = use_pos_equivariant
     f32[4]:  [mile_min, mile_max, combat_min, combat_max]
  2b. STSN v26 Extension Header (ONLY when version == 26, 4x u32):
     u32[0]: cand_decoder_layers (0 = v3 MLP pointer scorer, >0 = v4 Joint Candidate Decoder)
     u32[1]: v26_flags:
               bit0 = use_full_entity_seq
               bit1 = qk_norm
               bit2 = allow_cross_class
               bit3 = map_dag_v32
               bit4 = packed_i8_blocks
     u32[2]: reserved_0 (0)
     u32[3]: reserved_1 (0)
  3. Tensors (FP32: <u32 numel> + f32[numel]; Pre-quantized INT8 linear: <u32 n_out, u32 k_in> + f32[n_out] scale + i8[n_out*k_in] q):
     - global_enc (5) + global_norm (1)
     - entity_emb, type_emb, feat_enc, token_norm (8)
     - 5-slot mean-pooled bag: deck_upg_emb, deck_ench_emb, pool_slot_emb, pool_count_proj (2), pool_norm (6)
     - [v26 if use_full_entity_seq]: deck_pile_proj.weight, deck_tok_emb, deck_tok_norm.weight, relic_tok_emb, relic_tok_norm.weight (5)
     - if use_power_attach: power_enc (3)
     - if not use_pos_equivariant: seq_pos_emb, cand_pos_emb (2)
     - blocks[0..n_layers-1]: norm1, qkv, [q_norm, k_norm if qk_norm], proj, norm2, ffn.gate_up, ffn.down
     - final_norm (1)
     - mq_pool (5)
     - cand_sem_emb (1)
     - if cand_decoder_layers == 0: combat_scorer (7), macro_scorer (7)
     - else (v26 Joint Candidate Decoder):
         cand_in_g, cand_in_s, cand_in_d, cand_in_t (w,b), cand_in_norm (6)
         cand_blocks[0..cand_decoder_layers-1]:
           sa_norm, sa_qkv, [sa_q_norm, sa_k_norm], sa_proj,
           ca_q_norm_in, ca_q_proj, ca_kv_proj, [ca_q_norm, ca_k_norm], ca_proj,
           ffn_norm, ffn.gate_up, ffn.down
         cand_out_norm, cand_combat_out (w,b), cand_macro_out (w,b) (5)
     - v_win_head (5, fc0 sliced to [d, 2d]), v_mile_head (5, fc0 sliced to [d, 2d]),
       v_combat_head (5, fc0 sliced to [d, 2d])
"""
from __future__ import annotations

import argparse
import os
import struct
import sys
from typing import Any

import numpy as np
import torch

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
if os.path.join(ROOT, "python") not in sys.path:
    sys.path.insert(0, os.path.join(ROOT, "python"))

from sts2.model.transformer import E2Ev3ModelConfig, strip_state_dict_prefix as _strip_compile_prefix


def _extract_payload_v3(
    raw: Any, use_ema: bool = True
) -> tuple[dict[str, torch.Tensor], E2Ev3ModelConfig, dict[str, Any]]:
    if not isinstance(raw, dict):
        raise ValueError(f"Unsupported checkpoint payload type: {type(raw)}")

    meta: dict[str, Any] = {
        "version": raw.get("version"),
        "character": raw.get("character"),
        "update": raw.get("update"),
        "global_steps": raw.get("global_steps"),
        "best_eval_wr": raw.get("best_eval_wr"),
        "eval": raw.get("eval"),
    }

    if use_ema and "ema_model" in raw and isinstance(raw["ema_model"], dict):
        sd = _strip_compile_prefix(raw["ema_model"])
        meta["weights_source"] = "ema_model"
    elif "model" in raw and isinstance(raw["model"], dict):
        sd = _strip_compile_prefix(raw["model"])
        meta["weights_source"] = "model"
    else:
        sd = _strip_compile_prefix(raw)
        meta["weights_source"] = "raw_state_dict"

    if "deck_upg_emb.weight" not in sd or "pool_norm.weight" not in sd:
        raise ValueError(
            "Checkpoint does not appear to be an E2Ev3EntityTransformer "
            "(missing deck_upg_emb.weight / pool_norm.weight)."
        )

    cfg_dict = raw.get("cfg") or raw.get("model_cfg")
    if isinstance(cfg_dict, dict):
        valid_fields = set(E2Ev3ModelConfig.__dataclass_fields__.keys())
        filtered = {k: v for k, v in cfg_dict.items() if k in valid_fields}
        cfg = E2Ev3ModelConfig(**filtered)
    else:
        d_model = int(sd["entity_emb.weight"].shape[1])
        n_layers = 0
        while f"blocks.{n_layers}.norm1.weight" in sd:
            n_layers += 1
        cand_dec_layers = 0
        while f"cand_blocks.{cand_dec_layers}.sa_norm.weight" in sd:
            cand_dec_layers += 1
        d_ff = int(sd["blocks.0.ffn.down.weight"].shape[1])
        d_sem = int(sd["cand_sem_emb.weight"].shape[1])
        cfg = E2Ev3ModelConfig(
            d_model=d_model,
            n_layers=n_layers,
            n_heads=max(1, d_model // 64),
            d_ff=d_ff,
            d_sem=d_sem,
            entity_vocab=int(sd["entity_emb.weight"].shape[0]),
            token_type_vocab=int(sd["type_emb.weight"].shape[0]),
            cand_sem_vocab=int(sd["cand_sem_emb.weight"].shape[0]),
            mile_bins=int(sd["v_mile_head.3.weight"].shape[0]),
            combat_bins=int(sd["v_combat_head.3.weight"].shape[0]),
            use_power_attach=("power_enc.power_id_emb.weight" in sd),
            use_priv_critic=("priv_enc.eid_proj.weight" in sd),
            use_aux_hp=("aux_hp_head.0.weight" in sd),
            use_pos_equivariant=("seq_pos_emb" not in sd),
            use_full_entity_seq=("deck_pile_proj.weight" in sd),
            cand_decoder_layers=cand_dec_layers,
            qk_norm=("blocks.0.q_norm.weight" in sd),
        )
    return sd, cfg, meta


def _write_tensor(f, tensor: torch.Tensor, expected_numel: int, name: str) -> int:
    arr = np.ascontiguousarray(tensor.detach().cpu().to(torch.float32).numpy().reshape(-1))
    if arr.size != expected_numel:
        raise ValueError(f"Tensor '{name}' numel mismatch: got {arr.size}, expected {expected_numel}")
    if not np.all(np.isfinite(arr)):
        raise ValueError(f"Tensor '{name}' contains NaN or Inf!")
    f.write(struct.pack("<I", arr.size))
    f.write(arr.tobytes())
    return int(arr.size)


def _write_linear_i8(f, tensor: torch.Tensor, n_out: int, k_in: int, name: str) -> int:
    """
    Exact per-channel symmetric INT8 quantization matching `PackedLinearI8::build`:
      scale[o] = max(|W[o, :]|, 1e-8) / 127.0
      q[o, k]  = clamp(round_nearest_even(W[o, k] * (127.0 / max_abs[o])), -127, 127)
    Binary layout: <u32 n_out, u32 k_in> + f32[n_out] scale + i8[n_out * k_in] q
    """
    arr = np.ascontiguousarray(tensor.detach().cpu().to(torch.float32).numpy())
    if arr.shape != (n_out, k_in):
        raise ValueError(f"INT8 linear '{name}' shape mismatch: got {arr.shape}, expected {(n_out, k_in)}")
    if not np.all(np.isfinite(arr)):
        raise ValueError(f"INT8 linear '{name}' contains NaN or Inf!")
    max_abs = np.maximum(np.max(np.abs(arr), axis=1), np.float32(1e-8)).astype(np.float32)
    scale = (max_abs / np.float32(127.0)).astype(np.float32)
    inv_scale = (np.float32(127.0) / max_abs).astype(np.float32)
    q = np.clip(np.rint(arr * inv_scale[:, None]), -127.0, 127.0).astype(np.int8)
    q = np.ascontiguousarray(q)
    scale = np.ascontiguousarray(scale)
    f.write(struct.pack("<II", n_out, k_in))
    f.write(scale.tobytes())
    f.write(q.tobytes())
    return int(n_out * k_in)


def export_e2e_v3_bin(
    ckpt_path: str,
    out_path: str,
    use_ema: bool = True,
    dtype: str = "fp32",
    allow_cross_class: bool | None = None,
    map_dag_v32: bool | None = None,
) -> dict[str, Any]:
    dtype = dtype.lower().strip()
    if dtype not in ("fp32", "int8"):
        raise ValueError(f"Unsupported export dtype {dtype!r}; expected 'fp32' or 'int8'.")

    raw = torch.load(ckpt_path, map_location="cpu", weights_only=False)
    sd, cfg, meta = _extract_payload_v3(raw, use_ema=use_ema)

    d = cfg.d_model
    d_ff = cfg.d_ff
    d_sem = cfg.d_sem
    head_dim = d // cfg.n_heads
    g_in = cfg.global_f + cfg.relic_bits
    scorer_in = 3 * d + d_sem + cfg.cand_f
    base_seq_len = cfg.global_tokens + cfg.pooled_slots + cfg.max_active
    full_seq_len = base_seq_len + (cfg.max_deck_bag + cfg.max_relic_bag if cfg.use_full_entity_seq else 0)

    is_v4_arch = bool(cfg.use_full_entity_seq or cfg.cand_decoder_layers > 0 or cfg.qk_norm)
    packed_i8_blocks = (dtype == "int8")
    if packed_i8_blocks and ((d % 32) != 0 or (d_ff % 32) != 0):
        raise ValueError(f"INT8 block export requires d_model ({d}) and d_ff ({d_ff}) divisible by 32.")

    if allow_cross_class is None:
        allow_cross_class = bool(is_v4_arch or meta.get("character") == "mixed_all")
    if map_dag_v32 is None:
        map_dag_v32 = bool(is_v4_arch)

    use_v26 = bool(is_v4_arch or packed_i8_blocks or allow_cross_class or map_dag_v32)
    stsn_version = 26 if use_v26 else 25

    flags = (
        (1 if cfg.use_power_attach else 0)
        | ((1 if cfg.use_boss_preview else 0) << 1)
        | ((1 if cfg.use_pile_split else 0) << 2)
        | ((1 if cfg.use_conseq_1ply else 0) << 3)
        | ((1 if cfg.use_pos_equivariant else 0) << 4)
    )
    export_aux_hp = bool(cfg.use_aux_hp and "aux_hp_head.0.weight" in sd)
    v26_flags = (
        (1 if cfg.use_full_entity_seq else 0)
        | ((1 if cfg.qk_norm else 0) << 1)
        | ((1 if allow_cross_class else 0) << 2)
        | ((1 if map_dag_v32 else 0) << 3)
        | ((1 if packed_i8_blocks else 0) << 4)
        | ((1 if export_aux_hp else 0) << 5)
    )

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    total_params = 0
    i8_params = 0
    written_keys: list[str] = []

    def emit(key: str, expected_numel: int, tensor_override: torch.Tensor | None = None) -> None:
        nonlocal total_params
        if tensor_override is None:
            if key not in sd:
                raise KeyError(f"Missing expected tensor '{key}' in checkpoint {ckpt_path}")
            t = sd[key]
        else:
            t = tensor_override
        total_params += _write_tensor(f, t, expected_numel, key)
        written_keys.append(key)

    def emit_block_linear(key: str, n_out: int, k_in: int) -> None:
        nonlocal total_params, i8_params
        if key not in sd:
            raise KeyError(f"Missing expected tensor '{key}' in checkpoint {ckpt_path}")
        t = sd[key]
        if packed_i8_blocks:
            cnt = _write_linear_i8(f, t, n_out, k_in, key)
            total_params += cnt
            i8_params += cnt
        else:
            total_params += _write_tensor(f, t, n_out * k_in, key)
        written_keys.append(key)

    tmp_path = out_path + ".tmp"
    try:
        with open(tmp_path, "wb") as f:
            # Magic + Base Header (25x u32 + 4x f32)
            f.write(b"STSN")
            f.write(
                struct.pack(
                    "<25I4f",
                    stsn_version,
                    cfg.d_model,
                    cfg.n_heads,
                    cfg.n_layers,
                    cfg.d_ff,
                    cfg.d_sem,
                    cfg.global_f,
                    cfg.global_tokens,
                    cfg.pooled_slots,
                    cfg.max_active,
                    cfg.token_f,
                    cfg.relic_bits,
                    cfg.max_deck_bag,
                    cfg.max_relic_bag,
                    cfg.max_powers,
                    cfg.max_enemies,
                    cfg.power_vocab,
                    cfg.max_cands,
                    cfg.cand_f,
                    cfg.entity_vocab,
                    cfg.token_type_vocab,
                    cfg.cand_sem_vocab,
                    cfg.mile_bins,
                    cfg.combat_bins,
                    flags,
                    float(cfg.mile_min),
                    float(cfg.mile_max),
                    float(cfg.combat_min),
                    float(cfg.combat_max),
                )
            )
            if use_v26:
                f.write(struct.pack("<4I", cfg.cand_decoder_layers, v26_flags, 0, 0))

            # 1. Global stem + global_norm
            emit("global_enc.0.weight", (2 * d) * g_in)
            emit("global_enc.0.bias", 2 * d)
            emit("global_enc.1.weight", 2 * d)
            emit("global_enc.3.weight", (d * cfg.global_tokens) * (2 * d))
            emit("global_enc.3.bias", d * cfg.global_tokens)
            emit("global_norm.weight", d)

            # 2. Active Entity stem
            emit("entity_emb.weight", cfg.entity_vocab * d)
            emit("type_emb.weight", cfg.token_type_vocab * d)
            emit("feat_enc.0.weight", d * cfg.token_f)
            emit("feat_enc.0.bias", d)
            emit("feat_enc.1.weight", d)
            emit("feat_enc.3.weight", d * d)
            emit("feat_enc.3.bias", d)
            emit("token_norm.weight", d)

            # 3. 5 Mean-Pooled Bag Slots
            emit("deck_upg_emb.weight", 2 * d)
            emit("deck_ench_emb.weight", 24 * d)
            emit("pool_slot_emb.weight", cfg.pooled_slots * d)
            emit("pool_count_proj.weight", d * 1)
            emit("pool_count_proj.bias", d)
            emit("pool_norm.weight", d)

            # 3b. v4.0 Lossless Individual Deck (48) + Relic (40) Entity Tokenizers
            if cfg.use_full_entity_seq:
                emit("deck_pile_proj.weight", d * 6)
                emit("deck_tok_emb", d)
                emit("deck_tok_norm.weight", d)
                emit("relic_tok_emb", d)
                emit("relic_tok_norm.weight", d)

            # 4. Optional PowerAttachmentEncoder
            if cfg.use_power_attach:
                emit("power_enc.power_id_emb.weight", cfg.power_vocab * d)
                emit("power_enc.power_amt_proj.weight", (2 * d) * 3)
                emit("power_enc.power_amt_proj.bias", 2 * d)

            # 5. Optional non-equivariant positional embeddings (only for baseline ablation)
            if not cfg.use_pos_equivariant:
                emit("seq_pos_emb", base_seq_len * d)
                emit("cand_pos_emb", cfg.max_cands * d_sem)

            # 6. Transformer blocks
            for i in range(cfg.n_layers):
                p = f"blocks.{i}"
                emit(f"{p}.norm1.weight", d)
                emit_block_linear(f"{p}.qkv.weight", 3 * d, d)
                if cfg.qk_norm:
                    emit(f"{p}.q_norm.weight", head_dim)
                    emit(f"{p}.k_norm.weight", head_dim)
                emit_block_linear(f"{p}.proj.weight", d, d)
                emit(f"{p}.norm2.weight", d)
                emit_block_linear(f"{p}.ffn.gate_up.weight", 2 * d_ff, d)
                emit_block_linear(f"{p}.ffn.down.weight", d, d_ff)

            # 7. Final norm
            emit("final_norm.weight", d)

            # 8. Multi-Query Cross-Attention Pooling (5 learned queries)
            emit("mq_pool.queries", 5 * d)
            emit("mq_pool.q_proj.weight", d * d)
            emit("mq_pool.kv_proj.weight", (2 * d) * d)
            emit("mq_pool.out_proj.weight", d * d)
            emit("mq_pool.norm.weight", d)

            # 9. Candidate Scorer (v3 MLP or v4 Joint Candidate Decoder)
            emit("cand_sem_emb.weight", cfg.cand_sem_vocab * d_sem)
            if cfg.cand_decoder_layers > 0:
                emit("cand_in_g.weight", d * d)
                emit("cand_in_s.weight", d * d)
                emit("cand_in_d.weight", d * d)
                emit("cand_in_t.weight", d * (d_sem + cfg.cand_f))
                emit("cand_in_t.bias", d)
                emit("cand_in_norm.weight", d)
                for i in range(cfg.cand_decoder_layers):
                    p = f"cand_blocks.{i}"
                    emit(f"{p}.sa_norm.weight", d)
                    emit_block_linear(f"{p}.sa_qkv.weight", 3 * d, d)
                    if cfg.qk_norm:
                        emit(f"{p}.sa_q_norm.weight", head_dim)
                        emit(f"{p}.sa_k_norm.weight", head_dim)
                    emit_block_linear(f"{p}.sa_proj.weight", d, d)
                    emit(f"{p}.ca_q_norm_in.weight", d)
                    emit_block_linear(f"{p}.ca_q_proj.weight", d, d)
                    emit_block_linear(f"{p}.ca_kv_proj.weight", 2 * d, d)
                    if cfg.qk_norm:
                        emit(f"{p}.ca_q_norm.weight", head_dim)
                        emit(f"{p}.ca_k_norm.weight", head_dim)
                    emit_block_linear(f"{p}.ca_proj.weight", d, d)
                    emit(f"{p}.ffn_norm.weight", d)
                    emit_block_linear(f"{p}.ffn.gate_up.weight", 2 * d_ff, d)
                    emit_block_linear(f"{p}.ffn.down.weight", d, d_ff)
                emit("cand_out_norm.weight", d)
                emit("cand_combat_out.weight", 1 * d)
                emit("cand_combat_out.bias", 1)
                emit("cand_macro_out.weight", 1 * d)
                emit("cand_macro_out.bias", 1)
            else:
                for prefix in ("combat_scorer", "macro_scorer"):
                    emit(f"{prefix}.fc1.weight", d * scorer_in)
                    emit(f"{prefix}.fc1.bias", d)
                    emit(f"{prefix}.norm1.weight", d)
                    emit(f"{prefix}.fc2.weight", (d // 2) * d)
                    emit(f"{prefix}.fc2.bias", d // 2)
                    emit(f"{prefix}.out.weight", 1 * (d // 2))
                    emit(f"{prefix}.out.bias", 1)

            # 10. 3 Decoupled Value Heads (slice fc0 columns to [:2*d] -> exact has_priv=0!)
            for prefix, out_dim in (
                ("v_win_head", 1),
                ("v_mile_head", cfg.mile_bins),
                ("v_combat_head", cfg.combat_bins),
            ):
                w0_key = f"{prefix}.0.weight"
                if w0_key not in sd:
                    raise KeyError(f"Missing expected tensor '{w0_key}' in checkpoint {ckpt_path}")
                w0 = sd[w0_key]
                if w0.ndim != 2 or w0.shape[0] != d or w0.shape[1] < 2 * d:
                    raise ValueError(f"Unexpected shape for '{w0_key}': {tuple(w0.shape)}")
                emit(w0_key, d * (2 * d), tensor_override=w0[:, : 2 * d].contiguous())
                emit(f"{prefix}.0.bias", d)
                emit(f"{prefix}.1.weight", d)
                emit(f"{prefix}.3.weight", out_dim * d)
                emit(f"{prefix}.3.bias", out_dim)

            # 11. Optional aux_hp_head (v26_flags bit 5: exact has_priv=0 sliced fc0 [d//2, 2*d] -> 1)
            if export_aux_hp:
                w0_hp = sd["aux_hp_head.0.weight"]
                d_hp = d // 2
                if w0_hp.ndim != 2 or w0_hp.shape[0] != d_hp or w0_hp.shape[1] < 2 * d:
                    raise ValueError(f"Unexpected shape for 'aux_hp_head.0.weight': {tuple(w0_hp.shape)}")
                emit("aux_hp_head.0.weight", d_hp * (2 * d), tensor_override=w0_hp[:, : 2 * d].contiguous())
                emit("aux_hp_head.0.bias", d_hp)
                emit("aux_hp_head.1.weight", d_hp)
                emit("aux_hp_head.3.weight", 1 * d_hp)
                emit("aux_hp_head.3.bias", 1)

        # Strict accounting BEFORE atomic rename: only training-only priv_enc.* and aux_hp_head.* may be omitted!
        extra_keys = sorted(
            k for k in (set(sd.keys()) - set(written_keys))
            if not (k.startswith("priv_enc.") or k.startswith("aux_hp_head."))
        )
        if extra_keys:
            raise RuntimeError(
                f"[export_e2e_v3_bin] Unhandled non-training tensors in checkpoint: {extra_keys}. "
                "Refusing to silently drop weights!"
            )

        os.replace(tmp_path, out_path)
    except Exception:
        if os.path.exists(tmp_path):
            try:
                os.remove(tmp_path)
            except OSError:
                pass
        raise

    sz = os.path.getsize(out_path)
    print(
        f"[export_e2e_v3_bin] Exported STSN v{stsn_version} ({meta['weights_source']}, dtype={dtype}) -> {out_path}\n"
        f"  arch: {cfg.n_layers}L x {cfg.d_model}D (H={cfg.n_heads}, d_ff={cfg.d_ff}, d_sem={cfg.d_sem}, "
        f"T={full_seq_len}, cand_dec={cfg.cand_decoder_layers}, qk_norm={cfg.qk_norm})\n"
        f"  flags: power={cfg.use_power_attach}, boss={cfg.use_boss_preview}, "
        f"pile_split={cfg.use_pile_split}, 1ply={cfg.use_conseq_1ply}, equiv={cfg.use_pos_equivariant}, "
        f"cross_class={allow_cross_class}, map_dag_v32={map_dag_v32}\n"
        f"  exported tensors={len(written_keys)}, params={total_params:,} (int8={i8_params:,}), "
        f"size={sz:,} B ({sz / (1024*1024):.2f} MB)"
    )
    if meta.get("best_eval_wr") is not None:
        print(
            f"  ckpt info: update={meta.get('update')}, steps={meta.get('global_steps')}, "
            f"best_eval_wr={meta.get('best_eval_wr'):.4%}"
        )
    return {
        "stsn_version": stsn_version,
        "cfg": cfg,
        "meta": meta,
        "params": total_params,
        "i8_params": i8_params,
        "size_bytes": sz,
    }


def main() -> None:
    p = argparse.ArgumentParser(description="Export E2Ev3EntityTransformer (.pt) -> STSN v25/v26 (.bin)")
    p.add_argument("--ckpt", type=str, required=True, help="Path to E2E v3/v4 .pt checkpoint")
    p.add_argument("--out", type=str, required=True, help="Output .bin path")
    p.add_argument("--no-ema", action="store_true", help="Export raw `model` weights instead of `ema_model`")
    p.add_argument("--dtype", choices=["fp32", "int8"], default="fp32", help="Block linear storage dtype (int8 cuts v4_135m size ~3.3x)")
    p.add_argument("--allow-cross-class", action="store_true", default=None, help="Set v26 allow_cross_class flag (auto for v4/mixed_all)")
    p.add_argument("--no-cross-class", dest="allow_cross_class", action="store_false", help="Clear v26 allow_cross_class flag")
    p.add_argument("--map-dag-v32", action="store_true", default=None, help="Set v26 map_dag_v32 flag (auto for v4)")
    p.add_argument("--no-map-dag-v32", dest="map_dag_v32", action="store_false", help="Clear v26 map_dag_v32 flag")
    args = p.parse_args()
    export_e2e_v3_bin(
        args.ckpt,
        args.out,
        use_ema=not args.no_ema,
        dtype=args.dtype,
        allow_cross_class=args.allow_cross_class,
        map_dag_v32=args.map_dag_v32,
    )


if __name__ == "__main__":
    main()
