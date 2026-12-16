#!/usr/bin/env bash
# Launch STSN-2P Centralized 2-Player Co-op PPO Training on 4x8 = 32 RTX 5090 GPUs
# - Warm-starts from released 1P v0.115.0 Stage-8 SOTA (135M, 52.4% zero-shot 2P A10 WR!)
# - High-utilization 5090 pipeline: 2-half async ping-pong rollout + GPU-resident obs_buf +
#   torch.compile + FlashAttention-2 Q/K-aug SDPA + grad_ckpt + DDP bf16_compress_hook + no_sync
# - Standard PPO (10-iter Stage-0 adapter+critic warmup -> full-backbone WSD PPO)
# - Distributed unbiased multi-seed 21-pair eval (1,008 episodes, has_priv=0, EMA) every 50 iters
set -euo pipefail

unset PET_MASTER_ADDR PET_MASTER_PORT PET_NNODES PET_NODE_RANK PET_NPROC_PER_NODE \
      MASTER_ADDR MASTER_PORT WORLD_SIZE RANK LOCAL_RANK

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY_BIN="${PY_BIN:-/home/wangzeyuan/miniconda3/envs/embodied/bin}"
TORCHRUN="${PY_BIN}/torchrun"

NNODES="${NNODES:-4}"
NODE_RANK="${1:-${NODE_RANK:-0}}"
NPROC="${NPROC:-8}"
MASTER_ADDR="${MASTER_ADDR:-10.107.2.228}"
MASTER_PORT="${MASTER_PORT:-29691}"

RUN_NAME="${RUN_NAME:-coop_2p_v1_135m_21pairs_a10}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/${RUN_NAME}}"
INIT_1P_CKPT="${INIT_1P_CKPT:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/release/all_6char_a10_e2e_v41_v115_soup_135m_ema.pt}"
INIT_2P_CKPT="${INIT_2P_CKPT:-}"

NUM_ENVS="${NUM_ENVS:-128}"
ROLLOUT_STEPS="${ROLLOUT_STEPS:-128}"
MINIBATCH_SIZE="${MINIBATCH_SIZE:-1024}"
GRAD_ACCUM="${GRAD_ACCUM:-4}"
EPOCHS="${EPOCHS:-2}"
ITERS="${ITERS:-600}"
WARMUP_ITERS="${WARMUP_ITERS:-15}"
COOLDOWN_ITERS="${COOLDOWN_ITERS:-150}"
ADAPTER_WARMUP_ITERS="${ADAPTER_WARMUP_ITERS:-10}"
ADAPTER_LR="${ADAPTER_LR:-8.0e-5}"
LR="${LR:-1.5e-5}"
MIN_LR_FRAC="${MIN_LR_FRAC:-0.1}"
ENT_COMBAT="${ENT_COMBAT:-0.0015}"
ENT_MACRO="${ENT_MACRO:-0.004}"
ENT_MIN_SCALE="${ENT_MIN_SCALE:-0.25}"
W_MILE="${W_MILE:-0.25}"
MACRO_PG_WEIGHT="${MACRO_PG_WEIGHT:-1.25}"
CLIP_COEF="${CLIP_COEF:-0.15}"
VF_WIN_COEF="${VF_WIN_COEF:-0.5}"
VF_MILE_COEF="${VF_MILE_COEF:-0.5}"
CRITIC_WARMUP_ITERS="${CRITIC_WARMUP_ITERS:-0}"
HARD_SEED_PROB="${HARD_SEED_PROB:-0.0}"
HARD_SEED_PROBE_RETRIES="${HARD_SEED_PROBE_RETRIES:-2}"
HARD_SEED_BOUNDARY_RETRIES="${HARD_SEED_BOUNDARY_RETRIES:-6}"
PAIR_WEIGHTS="${PAIR_WEIGHTS:-}"
PER_PAIR_ADV_NORM="${PER_PAIR_ADV_NORM:-0}"
EVAL_EVERY="${EVAL_EVERY:-25}"
SAVE_EVERY="${SAVE_EVERY:-25}"
ARCHIVE_EVERY="${ARCHIVE_EVERY:-100}"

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

INIT_ARGS=()
if [[ -n "${INIT_2P_CKPT}" ]]; then
  INIT_ARGS=(--init-2p-ckpt "${INIT_2P_CKPT}")
elif [[ -n "${INIT_1P_CKPT}" ]]; then
  INIT_ARGS=(--init-1p-ckpt "${INIT_1P_CKPT}")
fi

BPPO_ARGS=()
if [[ "${CRITIC_WARMUP_ITERS}" != "0" ]]; then
  BPPO_ARGS+=(--critic-warmup-iters "${CRITIC_WARMUP_ITERS}")
fi
if [[ "${HARD_SEED_PROB}" != "0.0" && "${HARD_SEED_PROB}" != "0" ]]; then
  BPPO_ARGS+=(--hard-seed-prob "${HARD_SEED_PROB}" --hard-seed-probe-retries "${HARD_SEED_PROBE_RETRIES}" --hard-seed-boundary-retries "${HARD_SEED_BOUNDARY_RETRIES}")
fi
if [[ -n "${PAIR_WEIGHTS}" ]]; then
  BPPO_ARGS+=(--pair-weights "${PAIR_WEIGHTS}")
fi
if [[ "${PER_PAIR_ADV_NORM}" == "1" ]]; then
  BPPO_ARGS+=(--per-pair-adv-norm)
fi

exec "${TORCHRUN}" \
  --nnodes="${NNODES}" \
  --node_rank="${NODE_RANK}" \
  --nproc_per_node="${NPROC}" \
  --master_addr="${MASTER_ADDR}" \
  --master_port="${MASTER_PORT}" \
  -m sts2.train.ppo_2p \
  --preset coop_135m \
  "${INIT_ARGS[@]}" \
  "${BPPO_ARGS[@]}" \
  --resume auto \
  --ascension 10 \
  --fixed-pair -1 \
  --num-envs "${NUM_ENVS}" \
  --rollout-steps "${ROLLOUT_STEPS}" \
  --minibatch-size "${MINIBATCH_SIZE}" \
  --grad-accum "${GRAD_ACCUM}" \
  --grad-ckpt \
  --compile \
  --epochs "${EPOCHS}" \
  --iters "${ITERS}" \
  --schedule-mode wsd \
  --cooldown-iters "${COOLDOWN_ITERS}" \
  --adapter-warmup-iters "${ADAPTER_WARMUP_ITERS}" \
  --adapter-lr "${ADAPTER_LR}" \
  --warmup-iters "${WARMUP_ITERS}" \
  --lr "${LR}" \
  --min-lr-frac "${MIN_LR_FRAC}" \
  --use-muon \
  --w-win 1.0 \
  --w-mile "${W_MILE}" \
  --macro-pg-weight "${MACRO_PG_WEIGHT}" \
  --clip-coef "${CLIP_COEF}" \
  --ent-combat "${ENT_COMBAT}" \
  --ent-macro "${ENT_MACRO}" \
  --ent-min-scale "${ENT_MIN_SCALE}" \
  --vf-win-coef "${VF_WIN_COEF}" \
  --vf-mile-coef "${VF_MILE_COEF}" \
  --aux-hp-coef 0.25 \
  --priv-drop-prob 0.5 \
  --ema-decay 0.998 \
  --eval-every "${EVAL_EVERY}" \
  --eval-episodes 1008 \
  --eval-envs 32 \
  --eval-seed 990001 \
  --eval-ema \
  --save-dir "${SAVE_DIR}" \
  --save-every "${SAVE_EVERY}" \
  --archive-every "${ARCHIVE_EVERY}" \
  --log-every 1 \
  "${@:2}"
