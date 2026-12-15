"""
Export trained PyTorch E2Ev4CoopTransformer (STSN-2P) checkpoint (.pt) into flat
little-endian binary weight file (magic "STSN", version=27) for native C++20
AVX2/AVX-VNNI/AVX-512-VNNI CPU inference (`cpp/include/sts2/infer/coop_net_infer.hpp`
/ `sts2_mcts.dll`).

Inference-only lossless slimming (Strict No-S/L):
  - Drops training-only `priv_enc.*` (unused when `has_priv=0`).
  - Slices `v_win_head.0.weight`, `v_mile_head.0.weight`, `v_combat_head.0.weight`,
    and `aux_hp_head.0.weight` to their first `2 * d_model` columns (bit-exact to `has_priv=0`!).
  - Supports `--dtype int8` (default, per-channel symmetric INT8 matching `PackedLinearI8::build`,
    shrinking 140M STSN-2P from ~536 MB `.pt` -> ~172 MB `.bin` with instant native load)
    or `--dtype fp32` (for bit-exact parity debugging).

Format overview (magic "STSN", version=27):
  1. Magic (4B = "STSN")
  2. Header (28x u32 + 4x f32):
     u32[0..27]:
       [0]  version = 27
       [1]  d_model
       [2]  n_heads
       [3]  n_layers
       [4]  d_ff
       [5]  d_sem
       [6]  cand_decoder_layers
       [7]  global_f (160)
       [8]  relic_bits (208)
       [9]  player_ctx_f (8)
       [10] shared_ctx_f (8)
       [11] global_tokens (3)
       [12] pooled_slots_per_player (5)
       [13] max_active (67)
       [14] token_f (24)
       [15] max_deck_bag (48)
       [16] max_relic_bag (40)
       [17] max_powers (20)
       [18] max_enemies (6)
       [19] power_vocab (320)
       [20] max_cands (128)
       [21] cand_f (32)
       [22] entity_vocab (1408)
       [23] token_type_vocab (16)
       [24] cand_sem_vocab (44)
       [25] mile_bins (41)
       [26] combat_bins (41)
       [27] flags:
            bit0 = use_power_attach
            bit1 = qk_norm
            bit2 = packed_i8_blocks
            bit3 = has_aux_hp_head
     f32[0..3]: [mile_min, mile_max, combat_min, combat_max]
  3. Tensors (FP32: <u32 numel> + f32[numel]; INT8 block linear: <u32 n_out, u32 k_in> + f32[n_out] scale + i8[n_out*k_in] q):
     - Global stem: global_enc (5), global_norm (1), player_2p_proj (2), shared_2p_proj (2)
     - Entity stem: entity_emb, type_emb, feat_enc (5), token_norm
     - Pooled + Lossless Deck/Relic: deck_upg_emb, deck_ench_emb, pool_slot_emb, pool_count_proj (2),
       pool_norm, deck_pile_proj.weight, deck_tok_emb, deck_tok_norm, relic_tok_emb, relic_tok_norm
     - if use_power_attach: power_enc (3)
     - backbone_rel_bias [n_layers * n_heads * 3]
     - blocks[0..n_layers-1]: norm1, qkv (i8/f32), [q_norm, k_norm], proj (i8/f32), norm2, gate_up (i8/f32), down (i8/f32)
     - final_norm
     - mq_pool (5)
     - cand_sem_emb, cand_in_g, cand_in_s, cand_in_d, cand_in_owner, cand_in_t (w,b), cand_in_norm
     - cand_sa_rel_bias [cand_decoder_layers * n_heads * 3]
     - cand_ca_rel_bias [cand_decoder_layers * n_heads * 3]
     - cand_blocks[0..cand_decoder_layers-1]:
       sa_norm, sa_qkv (i8/f32), [sa_q_norm, sa_k_norm], sa_proj (i8/f32),
       ca_q_norm_in, ca_q_proj (i8/f32), ca_kv_proj (i8/f32), [ca_q_norm, ca_k_norm], ca_proj (i8/f32),
       ffn_norm, gate_up (i8/f32), down (i8/f32)
     - cand_out_norm, cand_combat_out (w,b), cand_macro_out (w,b)
     - v_win_head (5, fc0 sliced [:2*d]), v_mile_head (5, fc0 sliced [:2*d]), v_combat_head (5, fc0 sliced [:2*d])
     - if has_aux_hp_head: aux_hp_head (5, fc0 sliced [:2*d])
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

from sts2.model.export_bin import _write_linear_i8, _write_tensor
from sts2.model.transformer import strip_state_dict_prefix as _strip_compile_prefix
from sts2.model.transformer_2p import E2Ev4CoopModelConfig


def _extract_payload_coop(
    raw: Any, use_ema: bool = True
) -> tuple[dict[str, torch.Tensor], E2Ev4CoopModelConfig, dict[str, Any]]:
    if not isinstance(raw, dict):
        raise ValueError(f"Unsupported checkpoint payload type: {type(raw)}")

    meta: dict[str, Any] = dict(raw.get("meta", {})) if isinstance(raw.get("meta"), dict) else {}
    if use_ema and "ema_model" in raw and isinstance(raw["ema_model"], dict):
        sd = _strip_compile_prefix(raw["ema_model"])
        meta["weights_source"] = "ema_model"
    elif "model" in raw and isinstance(raw["model"], dict):
        sd = _strip_compile_prefix(raw["model"])
        meta["weights_source"] = "model"
    else:
        sd = _strip_compile_prefix(raw)
        meta["weights_source"] = "raw_state_dict"

    if "backbone_rel_bias" not in sd or "player_2p_proj.weight" not in sd:
        raise ValueError("Checkpoint does not appear to be an E2Ev4CoopTransformer (missing backbone_rel_bias / player_2p_proj).")

    cfg_dict = raw.get("cfg") or raw.get("model_cfg")
    if isinstance(cfg_dict, dict):
        valid_fields = set(E2Ev4CoopModelConfig.__dataclass_fields__.keys())
        cfg = E2Ev4CoopModelConfig(**{k: v for k, v in cfg_dict.items() if k in valid_fields})
    else:
        d_model = int(sd["entity_emb.weight"].shape[1])
        n_layers = int(sd["backbone_rel_bias"].shape[0])
        n_heads = int(sd["backbone_rel_bias"].shape[1])
        cand_dec_layers = int(sd["cand_sa_rel_bias"].shape[0])
        d_ff = int(sd["blocks.0.ffn.down.weight"].shape[1])
        d_sem = int(sd["cand_sem_emb.weight"].shape[1])
        cfg = E2Ev4CoopModelConfig(
            d_model=d_model,
            n_layers=n_layers,
            n_heads=n_heads,
            d_ff=d_ff,
            d_sem=d_sem,
            cand_decoder_layers=cand_dec_layers,
            entity_vocab=int(sd["entity_emb.weight"].shape[0]),
            token_type_vocab=int(sd["type_emb.weight"].shape[0]),
            cand_sem_vocab=int(sd["cand_sem_emb.weight"].shape[0]),
            mile_bins=int(sd["v_mile_head.3.weight"].shape[0]),
            combat_bins=int(sd["v_combat_head.3.weight"].shape[0]),
            use_power_attach=("power_enc.power_id_emb.weight" in sd),
            use_priv_critic=("priv_enc.eid_proj.weight" in sd),
            use_aux_hp=("aux_hp_head.0.weight" in sd),
            qk_norm=("blocks.0.q_norm.weight" in sd),
        )
    return sd, cfg, meta


def export_coop_2p_bin(
    ckpt_path: str,
    out_path: str,
    use_ema: bool = True,
    dtype: str = "int8",
) -> dict[str, Any]:
    dtype = dtype.lower().strip()
    if dtype not in ("fp32", "int8"):
        raise ValueError(f"Unsupported export dtype {dtype!r}; expected 'fp32' or 'int8'.")

    raw = torch.load(ckpt_path, map_location="cpu", weights_only=False)
    sd, cfg, meta = _extract_payload_coop(raw, use_ema=use_ema)

    d = cfg.d_model
    d_ff = cfg.d_ff
    d_sem = cfg.d_sem
    head_dim = d // cfg.n_heads
    g_in = cfg.global_f + cfg.relic_bits
    packed_i8_blocks = (dtype == "int8")
    if packed_i8_blocks and ((d % 32) != 0 or (d_ff % 32) != 0):
        raise ValueError(f"INT8 block export requires d_model ({d}) and d_ff ({d_ff}) divisible by 32.")

    export_aux_hp = bool(cfg.use_aux_hp and "aux_hp_head.0.weight" in sd)
    flags = (
        (1 if cfg.use_power_attach else 0)
        | ((1 if cfg.qk_norm else 0) << 1)
        | ((1 if packed_i8_blocks else 0) << 2)
        | ((1 if export_aux_hp else 0) << 3)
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
            f.write(b"STSN")
            f.write(
                struct.pack(
                    "<28I4f",
                    27,
                    cfg.d_model,
                    cfg.n_heads,
                    cfg.n_layers,
                    cfg.d_ff,
                    cfg.d_sem,
                    cfg.cand_decoder_layers,
                    cfg.global_f,
                    cfg.relic_bits,
                    cfg.player_ctx_f,
                    cfg.shared_ctx_f,
                    cfg.global_tokens,
                    cfg.pooled_slots_per_player,
                    cfg.max_active,
                    cfg.token_f,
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

            # 1. Global stem + 2P residual context projections
            emit("global_enc.0.weight", (2 * d) * g_in)
            emit("global_enc.0.bias", 2 * d)
            emit("global_enc.1.weight", 2 * d)
            emit("global_enc.3.weight", (2 * d) * (2 * d))
            emit("global_enc.3.bias", 2 * d)
            emit("global_norm.weight", d)
            emit("player_2p_proj.weight", d * cfg.player_ctx_f)
            emit("player_2p_proj.bias", d)
            emit("shared_2p_proj.weight", d * cfg.shared_ctx_f)
            emit("shared_2p_proj.bias", d)

            # 2. Active Entity stem
            emit("entity_emb.weight", cfg.entity_vocab * d)
            emit("type_emb.weight", cfg.token_type_vocab * d)
            emit("feat_enc.0.weight", d * cfg.token_f)
            emit("feat_enc.0.bias", d)
            emit("feat_enc.1.weight", d)
            emit("feat_enc.3.weight", d * d)
            emit("feat_enc.3.bias", d)
            emit("token_norm.weight", d)

            # 3. Pooled Bag Slots + Lossless Deck & Relic Tokenizers
            emit("deck_upg_emb.weight", 2 * d)
            emit("deck_ench_emb.weight", 24 * d)
            emit("pool_slot_emb.weight", cfg.pooled_slots_per_player * d)
            emit("pool_count_proj.weight", d * 1)
            emit("pool_count_proj.bias", d)
            emit("pool_norm.weight", d)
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

            # 5. Backbone Relative Owner Bias + 15L Transformer Blocks + Final Norm
            emit("backbone_rel_bias", cfg.n_layers * cfg.n_heads * 3)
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
            emit("final_norm.weight", d)

            # 6. Multi-Query Cross-Attention Pooling (5 learned queries)
            emit("mq_pool.queries", 5 * d)
            emit("mq_pool.q_proj.weight", d * d)
            emit("mq_pool.kv_proj.weight", (2 * d) * d)
            emit("mq_pool.out_proj.weight", d * d)
            emit("mq_pool.norm.weight", d)

            # 7. Joint Candidate Action Decoder + Owner Projection + Rel Biases
            emit("cand_sem_emb.weight", cfg.cand_sem_vocab * d_sem)
            emit("cand_in_g.weight", d * d)
            emit("cand_in_s.weight", d * d)
            emit("cand_in_d.weight", d * d)
            emit("cand_in_owner.weight", d * d)
            emit("cand_in_t.weight", d * (d_sem + cfg.cand_f))
            emit("cand_in_t.bias", d)
            emit("cand_in_norm.weight", d)
            emit("cand_sa_rel_bias", cfg.cand_decoder_layers * cfg.n_heads * 3)
            emit("cand_ca_rel_bias", cfg.cand_decoder_layers * cfg.n_heads * 3)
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

            # 8. 3 Decoupled Symmetric Value Heads (sliced fc0 [:2*d] -> exact has_priv=0)
            for prefix, out_dim in (
                ("v_win_head", 1),
                ("v_mile_head", cfg.mile_bins),
                ("v_combat_head", cfg.combat_bins),
            ):
                w0_key = f"{prefix}.0.weight"
                w0 = sd[w0_key]
                if w0.ndim != 2 or w0.shape[0] != d or w0.shape[1] < 2 * d:
                    raise ValueError(f"Unexpected shape for '{w0_key}': {tuple(w0.shape)}")
                emit(w0_key, d * (2 * d), tensor_override=w0[:, : 2 * d].contiguous())
                emit(f"{prefix}.0.bias", d)
                emit(f"{prefix}.1.weight", d)
                emit(f"{prefix}.3.weight", out_dim * d)
                emit(f"{prefix}.3.bias", out_dim)

            # 9. Optional Symmetric Per-Player Aux HP Head (sliced fc0 [:2*d] -> exact has_priv=0)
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

        os.replace(tmp_path, out_path)
    except Exception:
        if os.path.exists(tmp_path):
            try:
                os.remove(tmp_path)
            except OSError:
                pass
        raise

    written_set = set(written_keys)
    skipped_keys = sorted(k for k in sd.keys() if k not in written_set)
    unexpected_skipped = [k for k in skipped_keys if not k.startswith("priv_enc.")]
    if unexpected_skipped:
        raise RuntimeError(f"Unexpected unexported tensors in STSN-2P checkpoint: {unexpected_skipped}")

    size_mb = os.path.getsize(out_path) / (1024 * 1024)
    return {
        "stsn_version": 27,
        "dtype": dtype,
        "out_path": out_path,
        "size_mb": round(size_mb, 2),
        "total_params": total_params,
        "i8_params": i8_params,
        "written_tensors": len(written_keys),
        "skipped_priv_tensors": len(skipped_keys),
        "meta": meta,
    }


def main() -> None:
    ap = argparse.ArgumentParser(description="Export STSN-2P (.pt) to native C++ STSN v27 binary (.bin)")
    ap.add_argument("--ckpt", required=True, help="Path to STSN-2P PyTorch checkpoint (.pt)")
    ap.add_argument("--out", required=True, help="Output .bin path")
    ap.add_argument("--dtype", choices=("int8", "fp32"), default="int8", help="Block linear storage dtype")
    ap.add_argument("--no-ema", action="store_true", help="Use raw model weights instead of ema_model if both exist")
    args = ap.parse_args()

    info = export_coop_2p_bin(args.ckpt, args.out, use_ema=not args.no_ema, dtype=args.dtype)
    print(
        f"[export_coop_bin] Exported STSN v{info['stsn_version']} ({info['dtype'].upper()}) -> {info['out_path']} "
        f"({info['size_mb']:.2f} MB, {info['total_params']:,} params, {info['i8_params']:,} INT8, "
        f"{info['written_tensors']} tensors, dropped {info['skipped_priv_tensors']} priv_enc tensors)"
    )


if __name__ == "__main__":
    main()
