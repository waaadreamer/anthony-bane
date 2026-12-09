#!/usr/bin/env bash
# Launch STS2 E2E v4.0 Stage-2B 6-Character Dynamic Auto-Ban -> Clean WSD Cooldown (4-node 32x RTX 5090)
# First 350M steps: per-character dynamic pick-rate Auto-Ban (prob=0.35, k=8, thresh=0.45) at lr=1.0e-5
# Final 350M steps: 100% clean unbanned distribution + WSD Cosine Cooldown (1.0e-5 -> 1.0e-6)
set -euo pipefail

unset PET_MASTER_ADDR PET_MASTER_PORT PET_NNODES PET_NODE_RANK PET_NPROC_PER_NODE \
      WORLD_SIZE RANK LOCAL_RANK

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY_BIN="${PY_BIN:-/mnt/vepfs/base2/wangzeyuan/miniconda3/envs/embodied/bin}"
TORCHRUN="${PY_BIN}/torchrun"

NNODES="${NNODES:-4}"
NODE_RANK="${NODE_RANK:-0}"
NPROC="${NPROC:-8}"
MASTER_ADDR="${MASTER_ADDR:-10.107.2.228}"
MASTER_PORT="${MASTER_PORT:-29662}"
RUN_NAME="${RUN_NAME:-e2e_v40_stage2b_autoban_135m_6char_rl}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/${RUN_NAME}}"
INIT_CKPT="${INIT_CKPT:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v40_stage2a_v2_135m_6char_rl/best_unbiased.pt}"

TOTAL_STEPS="${TOTAL_STEPS:-700000000}"
COOLDOWN_STEPS="${COOLDOWN_STEPS:-350000000}"
AUTO_BAN_STOP="${AUTO_BAN_STOP:-350000000}"
N_ENVS="${N_ENVS:-64}"
ROLLOUT_STEPS="${ROLLOUT_STEPS:-128}"
MICROBATCH="${MICROBATCH:-256}"
PPO_EPOCHS="${PPO_EPOCHS:-2}"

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
  -m sts2.train.ppo \
  --preset v4_135m \
  --character mixed_all \
  --ascension 10 \
  --map-dag-v32 \
  --allow-cross-class \
  --init-ckpt "${INIT_CKPT}" \
  --resume auto \
  --n-envs "${N_ENVS}" \
  --rollout-steps "${ROLLOUT_STEPS}" \
  --microbatch-size "${MICROBATCH}" \
  --ppo-epochs "${PPO_EPOCHS}" \
  --total-steps "${TOTAL_STEPS}" \
  --optimizer muon \
  --schedule-mode wsd \
  --batch-stages "262144" \
  --lr-stages "1.0e-5" \
  --min-lr 1.0e-6 \
  --cooldown-steps "${COOLDOWN_STEPS}" \
  --lr-warmup-updates 15 \
  --critic-warmup-updates 0 \
  --vf-coef 0.25 \
  --hard-seed-prob 0.0 \
  --auto-ban-prob 0.35 \
  --auto-ban-k 8 \
  --auto-ban-thresh 0.45 \
  --auto-ban-stop-steps "${AUTO_BAN_STOP}" \
  --auto-ban-sync-every 20 \
  --dense-reward-shaping \
  --dense-reward-unlock-wr 0.0 \
  --alpha-mile-start 0.0 \
  --alpha-mile-min 0.0 \
  --alpha-mile-warmup-updates 0 \
  --combat-practice-prob 0.0 \
  --lethal-assist-prob 0.0 \
  --priv-dropout 0.50 \
  --ent-coef-combat 0.0004 \
  --ent-coef-macro 0.0020 \
  --ent-min-scale 0.20 \
  --macro-pg-weight 1.0 \
  --ema-decay 0.998 \
  --eval-ema \
  --eval-every-updates 50 \
  --eval-episodes 2048 \
  --eval-envs 64 \
  --eval-seed 990001 \
  --save-every-updates 50 \
  --log-every-updates 5 \
  --bf16 \
  --compile \
  --cudagraph \
  --save-dir "${SAVE_DIR}" \
  "$@"
