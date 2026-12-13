#!/usr/bin/env bash
set -euo pipefail

# Stage 7: v4.1 (135M) STS2 Beta v0.115.0 Self-Play Online L4_vwin PIMC-MCTS Distillation (Expert Iteration R2)
# - Student + Frozen Teacher initialized from v4.1 SOTA (best_unbiased.pt: 89.36% 0-ply / 90.90% L4_vwin MCTS on v0.115.0)
# - Exact L4_vwin (W=8, K=16, sel_tiered, LethalSolver + TT + LoopFF) on v0.115.0 build/libsts2_search.so
# - Exact 1/6 balance across 32 GPUs (ranks 0..29 per-char, ranks 30..31 mixed_all)
# - 100M steps (Upd 763, ~9.5h @ ~2.86K sps), gentler LR 2e-5 -> 2e-6 to avoid late drift past Upd 650
# - Focused KL upweight (4.0x) on MCTS-searched steps + 1.0x anchor on non-searched steps
# - Zero critic shock: combat_practice=0, vc_coef=0, dense_reward=True, alpha_mc=0.35

NODE_RANK="${1:-0}"
NNODES="${NNODES:-4}"
NPROC="${NPROC:-8}"
MASTER_ADDR="${MASTER_ADDR:-10.107.2.228}"
MASTER_PORT="${MASTER_PORT:-29688}"

INIT_CKPT="${INIT_CKPT:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v40_stage6_v115_eval/best_unbiased.pt}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage7_v115_self_mcts_135m_6char}"
TOTAL_STEPS="${TOTAL_STEPS:-100000000}"

unset PET_MASTER_ADDR PET_MASTER_PORT PET_NNODES PET_NODE_RANK PET_NPROC_PER_NODE
unset MASTER_ADDR MASTER_PORT WORLD_SIZE RANK LOCAL_RANK
export NCCL_IB_DISABLE=1
export NCCL_SOCKET_IFNAME=eth0
export GLOO_SOCKET_IFNAME=eth0
export OMP_NUM_THREADS=4
export PYTHONPATH="/mnt/vepfs/base2/wangzeyuan/sts2_sim/anthony-bane-v4/python:${PYTHONPATH:-}"

mkdir -p "${SAVE_DIR}"
cd /mnt/vepfs/base2/wangzeyuan/sts2_sim/anthony-bane-v4

exec /home/wangzeyuan/miniconda3/envs/embodied/bin/torchrun \
  --nnodes="${NNODES}" \
  --nproc_per_node="${NPROC}" \
  --node_rank="${NODE_RANK}" \
  --master_addr="${MASTER_ADDR:-10.107.2.228}" \
  --master_port="${MASTER_PORT:-29688}" \
  -m sts2.train.distill_v4 \
  --preset v4_135m \
  --init-ckpt "${INIT_CKPT}" \
  --save-dir "${SAVE_DIR}" \
  --resume auto \
  --n-envs 64 \
  --rollout-steps 64 \
  --global-batch-size 131072 \
  --microbatch-size 128 \
  --total-steps "${TOTAL_STEPS}" \
  --optimizer muon \
  --lr 2e-5 \
  --min-lr 2e-6 \
  --lr-warmup-steps 4000000 \
  --muon-lr-mult 1.0 \
  --max-grad-norm 1.0 \
  --ema-decay 0.995 \
  --alpha-mc 0.35 \
  --teacher-temp 0.85 \
  --priv-dropout 0.50 \
  --combat-practice-prob 0.0 \
  --vw-coef 0.5 \
  --vm-coef 0.25 \
  --vc-coef 0.0 \
  --hp-coef 0.25 \
  --allow-cross-class \
  --mcts-rollout \
  --mcts-trigger sel_tiered \
  --mcts-env-frac 1.0 \
  --mcts-worlds 8 \
  --mcts-sims 16 \
  --mcts-use-lethal \
  --mcts-sharp-alpha 0.25 \
  --mcts-kl-weight 4.0 \
  --ascension 10 \
  --bf16 \
  --compile \
  --eval-every-updates 50 \
  --eval-episodes-per-rank 64 \
  --eval-envs 32 \
  --eval-seed 990001 \
  --save-every-updates 100 \
  --log-every-updates 5 \
  --seed 8001
