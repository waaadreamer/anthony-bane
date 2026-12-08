#!/usr/bin/env bash
# Launch STS2 E2E v4.0 Stage-1 6-Character Streaming Distillation (single or multi-node DDP)
# Usage (on each node, e.g. a00/a01/a02/a15):
#   NNODES=4 NODE_RANK=0 MASTER_ADDR=10.107.2.228 RUN_NAME=v40_stage1_135m_6char \
#     bash scripts/launch_v4_stage1_ddp.sh [--mcts-rollout] [--allow-cross-class] [...]
set -euo pipefail

unset PET_MASTER_ADDR PET_MASTER_PORT PET_NNODES PET_NODE_RANK PET_NPROC_PER_NODE \
      MASTER_ADDR_OLD WORLD_SIZE RANK LOCAL_RANK

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY_BIN="${PY_BIN:-/mnt/vepfs/base2/wangzeyuan/miniconda3/envs/embodied/bin}"
TORCHRUN="${PY_BIN}/torchrun"

NNODES="${NNODES:-4}"
NODE_RANK="${NODE_RANK:-0}"
NPROC="${NPROC:-8}"
MASTER_ADDR="${MASTER_ADDR:-10.107.2.228}"
MASTER_PORT="${MASTER_PORT:-29640}"
RUN_NAME="${RUN_NAME:-e2e_v40_stage1_135m_6char}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/${RUN_NAME}}"

PRESET="${PRESET:-v4_135m}"
TOTAL_STEPS="${TOTAL_STEPS:-1000000000}"
N_ENVS="${N_ENVS:-128}"
ROLLOUT_STEPS="${ROLLOUT_STEPS:-64}"
MICROBATCH="${MICROBATCH:-256}"
GLOBAL_BATCH="${GLOBAL_BATCH:-65536}"
LR="${LR:-3e-4}"
MIN_LR="${MIN_LR:-3e-5}"
WARMUP_STEPS="${WARMUP_STEPS:-10000000}"
ALPHA_MC="${ALPHA_MC:-0.50}"
EVAL_EVERY="${EVAL_EVERY:-50}"
EVAL_EPS_PER_RANK="${EVAL_EPS_PER_RANK:-64}"
EVAL_ENVS="${EVAL_ENVS:-64}"
SAVE_EVERY="${SAVE_EVERY:-50}"

export PYTHONPATH="${REPO_DIR}/python"
export OMP_NUM_THREADS=4
export MKL_NUM_THREADS=4
export NCCL_IB_DISABLE="${NCCL_IB_DISABLE:-1}"
export NCCL_SOCKET_IFNAME="${NCCL_SOCKET_IFNAME:-eth0}"
export GLOO_SOCKET_IFNAME="${GLOO_SOCKET_IFNAME:-eth0}"
export NCCL_SOCKET_NTHREADS="${NCCL_SOCKET_NTHREADS:-4}"
export NCCL_NSOCKS_PERTHREAD="${NCCL_NSOCKS_PERTHREAD:-4}"
export NCCL_BUFFSIZE="${NCCL_BUFFSIZE:-8388608}"
export TORCH_NCCL_ASYNC_ERROR_HANDLING=1
export TORCH_NCCL_BLOCKING_WAIT=1

mkdir -p "${SAVE_DIR}"
cd "${REPO_DIR}"

exec "${TORCHRUN}" \
  --nnodes="${NNODES}" \
  --node_rank="${NODE_RANK}" \
  --nproc_per_node="${NPROC}" \
  --master_addr="${MASTER_ADDR}" \
  --master_port="${MASTER_PORT}" \
  -m sts2.train.distill_v4 \
  --preset "${PRESET}" \
  --characters "defect,ironclad,silent,regent,necrobinder,fool" \
  --n-envs "${N_ENVS}" \
  --rollout-steps "${ROLLOUT_STEPS}" \
  --microbatch-size "${MICROBATCH}" \
  --global-batch-size "${GLOBAL_BATCH}" \
  --total-steps "${TOTAL_STEPS}" \
  --optimizer muon \
  --lr "${LR}" \
  --min-lr "${MIN_LR}" \
  --lr-warmup-steps "${WARMUP_STEPS}" \
  --alpha-mc "${ALPHA_MC}" \
  --priv-dropout 0.50 \
  --combat-practice-prob 0.25 \
  --lethal-assist-prob 0.0 \
  --bf16 \
  --compile \
  --eval-every-updates "${EVAL_EVERY}" \
  --eval-episodes-per-rank "${EVAL_EPS_PER_RANK}" \
  --eval-envs "${EVAL_ENVS}" \
  --save-every-updates "${SAVE_EVERY}" \
  --log-every-updates 5 \
  --save-dir "${SAVE_DIR}" \
  --resume auto \
  "$@"
