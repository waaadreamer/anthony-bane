"""
Hybrid Muon + AdamW optimizer for E2Ev2EntityTransformer.

- Hidden 2D Transformer backbone matrices (`blocks.*` & `mq_pool.*` 2D weights) are updated with
  Muon (Nesterov momentum + 5-step BF16 Newton-Schulz orthogonalization + Kimi K2 RMS-aligned
  scaling `0.2 * sqrt(max(m, n))` + decoupled weight decay).
- All embeddings, input encoders, policy/value heads, norms, biases, and 1D learned queries are
  updated with fused AdamW.

Because the Kimi K2 RMS factor `0.2 * sqrt(max(m, n))` aligns Muon's per-element update RMS with
AdamW (~0.2), a single scalar learning rate schedule (`lr_now`) updates both optimizers smoothly
via standard `optimizer.param_groups`.
"""
from __future__ import annotations

import math
from typing import Any, Iterable

import torch
import torch.nn as nn


def zeropower_via_newtonschulz5(G: torch.Tensor, steps: int = 5) -> torch.Tensor:
    """
    Approximate polar factor U V^T of a 2D matrix G via 5-step quintic Newton-Schulz iteration
    (Keller Jordan et al. coefficients: a=3.4445, b=-4.7750, c=2.0315).
    Runs in BF16 on CUDA for Tensor Core speed and FP32 on CPU.
    """
    assert G.ndim == 2
    a, b, c = (3.4445, -4.7750, 2.0315)
    compute_dtype = torch.bfloat16 if G.is_cuda else torch.float32
    X = G.to(dtype=compute_dtype)
    transposed = X.size(0) > X.size(1)
    if transposed:
        X = X.T
    # Spectral norm <= Frobenius norm; normalize so singular values start in [0, 1].
    X = X / (X.norm() + 1e-7)
    for _ in range(steps):
        A = X @ X.T
        B = b * A + c * (A @ A)
        X = a * X + B @ X
    if transposed:
        X = X.T
    return X


def zeropower_via_newtonschulz5_batched(G_batch: torch.Tensor, steps: int = 5) -> torch.Tensor:
    """
    Batched polar-factor approximation over a stack of same-shape 2D matrices `(K, m, n)`
    using `torch.bmm`. Mathematically identical to per-matrix `zeropower_via_newtonschulz5`.
    """
    assert G_batch.ndim == 3
    a, b, c = (3.4445, -4.7750, 2.0315)
    compute_dtype = torch.bfloat16 if G_batch.is_cuda else torch.float32
    X = G_batch.to(dtype=compute_dtype)
    transposed = X.size(-2) > X.size(-1)
    if transposed:
        X = X.transpose(-2, -1)
    norm = X.norm(dim=(-2, -1), keepdim=True)
    X = X / (norm + 1e-7)
    for _ in range(steps):
        A = torch.bmm(X, X.transpose(-2, -1))
        B = b * A + c * torch.bmm(A, A)
        X = a * X + torch.bmm(B, X)
    if transposed:
        X = X.transpose(-2, -1)
    return X


def split_muon_adamw_params(
    model: nn.Module,
) -> tuple[list[nn.Parameter], list[nn.Parameter]]:
    """
    Split trainable parameters into (muon_params, adamw_params) cleanly, unwrapping
    DDP (`module.`) and `torch.compile` (`_orig_mod.`) prefixes.
    """
    muon_params: list[nn.Parameter] = []
    adamw_params: list[nn.Parameter] = []
    for raw_name, p in model.named_parameters():
        if not p.requires_grad:
            continue
        name = raw_name.replace("module.", "").replace("_orig_mod.", "")
        is_hidden_2d = (
            p.ndim == 2
            and (
                name.startswith("blocks.")
                or name.startswith("mq_pool.")
                or name.startswith("cand_decoder_blocks.")
            )
        )
        if is_hidden_2d:
            muon_params.append(p)
        else:
            adamw_params.append(p)
    return muon_params, adamw_params


class HybridMuonAdamW(torch.optim.Optimizer):
    """
    Single torch.optim.Optimizer combining Muon (hidden 2D Transformer matrices) and
    AdamW (embeddings, input/output heads, norms, biases, queries).

    Exposes unified `param_groups`, `step()`, `zero_grad()`, `state_dict()`, and
    `load_state_dict()` so existing LR schedulers and checkpoint code work transparently.
    """

    def __init__(
        self,
        muon_params: Iterable[nn.Parameter],
        adamw_params: Iterable[nn.Parameter],
        lr: float = 1e-4,
        muon_lr_mult: float = 1.0,
        muon_momentum: float = 0.95,
        muon_nesterov: bool = True,
        muon_ns_steps: int = 5,
        weight_decay: float = 1e-4,
        adam_betas: tuple[float, float] = (0.9, 0.999),
        adam_eps: float = 1e-5,
        use_fused_adamw: bool = False,
        compile_ns: bool = False,
    ) -> None:
        muon_list = list(muon_params)
        adamw_list = list(adamw_params)
        param_groups: list[dict[str, Any]] = []
        if muon_list:
            param_groups.append(
                {
                    "params": muon_list,
                    "kind": "muon",
                    "lr": float(lr),
                    "lr_mult": float(muon_lr_mult),
                    "momentum": float(muon_momentum),
                    "nesterov": bool(muon_nesterov),
                    "ns_steps": int(muon_ns_steps),
                    "weight_decay": float(weight_decay),
                }
            )
        if adamw_list:
            param_groups.append(
                {
                    "params": adamw_list,
                    "kind": "adamw",
                    "lr": float(lr),
                    "lr_mult": 1.0,
                    "betas": adam_betas,
                    "eps": float(adam_eps),
                    "weight_decay": float(weight_decay),
                }
            )
        defaults = dict(lr=float(lr), weight_decay=float(weight_decay))
        super().__init__(param_groups, defaults)

        self._compile_ns = bool(compile_ns)
        self._ns_batched_cache: dict[int, Any] = {}

        # Delegate AdamW group to PyTorch's fast (fused on CUDA) AdamW implementation
        self._adamw: torch.optim.AdamW | None = None
        if adamw_list:
            kw: dict[str, Any] = {
                "lr": float(lr),
                "betas": adam_betas,
                "eps": float(adam_eps),
                "weight_decay": float(weight_decay),
            }
            if use_fused_adamw and adamw_list[0].is_cuda:
                kw["fused"] = True
            self._adamw = torch.optim.AdamW(adamw_list, **kw)

    def _get_ns_batched_fn(self, ns_steps: int, is_cuda: bool) -> Any:
        if not (self._compile_ns and is_cuda):
            return zeropower_via_newtonschulz5_batched
        fn = self._ns_batched_cache.get(ns_steps)
        if fn is None:
            def _fixed_steps_ns(G_batch: torch.Tensor) -> torch.Tensor:
                return zeropower_via_newtonschulz5_batched(G_batch, steps=ns_steps)
            fn = torch.compile(_fixed_steps_ns)
            self._ns_batched_cache[ns_steps] = fn
        return fn

    def zero_grad(self, set_to_none: bool = True) -> None:
        super().zero_grad(set_to_none=set_to_none)

    @torch.no_grad()
    def step(self, closure: Any = None) -> Any:
        loss = None
        if closure is not None:
            with torch.enable_grad():
                loss = closure()

        for group in self.param_groups:
            kind = group["kind"]
            eff_lr = float(group["lr"]) * float(group.get("lr_mult", 1.0))
            if kind == "adamw":
                if self._adamw is not None:
                    for apg in self._adamw.param_groups:
                        apg["lr"] = eff_lr
                        apg["weight_decay"] = float(group["weight_decay"])
                    self._adamw.step()
            elif kind == "muon":
                beta = float(group["momentum"])
                nesterov = bool(group["nesterov"])
                ns_steps = int(group["ns_steps"])
                wd = float(group["weight_decay"])
                params: list[torch.Tensor] = []
                grads: list[torch.Tensor] = []
                bufs: list[torch.Tensor] = []
                for p in group["params"]:
                    g = p.grad
                    if g is None:
                        continue
                    st = self.state[p]
                    if "momentum_buffer" not in st:
                        st["momentum_buffer"] = torch.zeros_like(g)
                    params.append(p)
                    grads.append(g)
                    bufs.append(st["momentum_buffer"])
                if not params:
                    continue

                if params[0].is_cuda:
                    # Fused momentum + Nesterov + decoupled weight decay
                    torch._foreach_mul_(bufs, beta)
                    torch._foreach_add_(bufs, grads)
                    upds = torch._foreach_add(grads, bufs, alpha=beta) if nesterov else bufs
                    if wd > 0.0:
                        torch._foreach_mul_(params, 1.0 - eff_lr * wd)

                    # Shape-grouped batched Newton-Schulz via torch.bmm
                    by_key: dict[tuple[torch.Size, torch.dtype], list[int]] = {}
                    for idx, p in enumerate(params):
                        by_key.setdefault((p.shape, p.dtype), []).append(idx)

                    ns_fn = self._get_ns_batched_fn(ns_steps, is_cuda=True)
                    use_compiled_fn = self._compile_ns
                    for (shp, p_dtype), idxs in by_key.items():
                        rms_scale = 0.2 * math.sqrt(float(max(shp[0], shp[1])))
                        stacked = torch.stack([upds[i] for i in idxs], dim=0)
                        ortho_b = ns_fn(stacked) if use_compiled_fn else ns_fn(stacked, steps=ns_steps)
                        ortho_b = ortho_b.to(dtype=p_dtype)
                        if len(idxs) == 1:
                            params[idxs[0]].add_(ortho_b[0], alpha=-eff_lr * rms_scale)
                        else:
                            torch._foreach_add_(
                                [params[i] for i in idxs],
                                list(ortho_b.unbind(0)),
                                alpha=-eff_lr * rms_scale,
                            )
                else:
                    for p, g, buf in zip(params, grads, bufs):
                        buf.mul_(beta).add_(g)
                        upd = g.add(buf, alpha=beta) if nesterov else buf
                        ortho = zeropower_via_newtonschulz5(upd, steps=ns_steps)
                        rms_scale = 0.2 * math.sqrt(float(max(p.size(0), p.size(1))))
                        if wd > 0.0:
                            p.mul_(1.0 - eff_lr * wd)
                        p.add_(ortho.to(dtype=p.dtype), alpha=-eff_lr * rms_scale)
        return loss

    def state_dict(self) -> dict[str, Any]:
        return {
            "muon_base": super().state_dict(),
            "adamw": self._adamw.state_dict() if self._adamw is not None else None,
        }

    def load_state_dict(self, state_dict: dict[str, Any]) -> None:
        if "muon_base" in state_dict:
            super().load_state_dict(state_dict["muon_base"])
            if self._adamw is not None and state_dict.get("adamw") is not None:
                self._adamw.load_state_dict(state_dict["adamw"])
        else:
            super().load_state_dict(state_dict)

    def move_state_to(self, device: torch.device) -> None:
        for state in self.state.values():
            for k, v in state.items():
                if isinstance(v, torch.Tensor):
                    state[k] = v.to(device)
        if self._adamw is not None:
            for state in self._adamw.state.values():
                for k, v in state.items():
                    if isinstance(v, torch.Tensor):
                        state[k] = v.to(device)
