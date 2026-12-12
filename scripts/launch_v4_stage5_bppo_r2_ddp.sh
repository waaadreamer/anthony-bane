#!/usr/bin/env bash
# Launch STS2 E2E v4.1 Stage-5: Online Boundary-Seed Protected-Critic PPO (B-PPO Round 2) on 4-node 32x RTX 5090
# - Initialized from Stage 4 Soup best_unbiased.pt (soup_s3_s4_a050.pt: 88.35% 0-ply 24k / 89.84% 8x16 MCTS)
# - Two-Tier C++ Online Boundary Filter (Fresh loss -> Probe x2 -> win promotes to Boundary x6; 0/3 dropped)
# - Critic Protection (vf_loss & aux_hp_loss strictly on fresh was_hard_seed==0 steps)
# - Per-Source Advantage Normalization (fresh & hard advantages separately zero-mean/unit-std)
# - Balanced 32-GPU allocation: defect(5), ironclad(6), silent(5), regent(5), necrobinder(5), fool(6)
# - WSD 350M steps (~5.2h, Upd 1,335): 250M @ (lr=1.0e-5, hs=0.45) -> 100M cosine cooldown (lr->1.0e-6, hs->0.0)
# - save-every-updates=40 -> permanent snapshots at Upd 200, 400, 600, 800, 1000 (near cooldown start), 1200, 1335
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
MASTER_PORT="${MASTER_PORT:-29686}"
RUN_NAME="${RUN_NAME:-e2e_v40_stage5_bppo_r2_135m_6char}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/${RUN_NAME}}"
INIT_CKPT="${INIT_CKPT:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v40_stage4_soup_eval/best_unbiased.pt}"

TOTAL_STEPS="${TOTAL_STEPS:-350000000}"
COOLDOWN_STEPS="${COOLDOWN_STEPS:-100000000}"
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
  --char-rank-counts "5,6,5,5,5,6" \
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
  --lr-warmup-updates 25 \
  --critic-warmup-updates 10 \
  --vf-coef 0.25 \
  --hard-seed-prob 0.45 \
  --hard-seed-unlock-wr 0.0 \
  --hard-seed-retries 2 \
  --hard-seed-boundary-retries 6 \
  --hard-seed-cooldown-end 0.0 \
  --hard-seed-protect-critic \
  --hard-seed-separate-norm \
  --dense-reward-shaping \
  --dense-reward-unlock-wr 0.0 \
  --alpha-mile-start 0.0 \
  --alpha-mile-min 0.0 \
  --alpha-mile-warmup-updates 0 \
  --combat-practice-prob 0.0 \
  --lethal-assist-prob 0.0 \
  --priv-dropout 0.50 \
  --ent-coef-combat 0.0004 \
  --ent-coef-macro 0.0012 \
  --ent-min-scale 0.20 \
  --macro-pg-weight 1.5 \
  --ema-decay 0.998 \
  --eval-ema \
  --eval-every-updates 50 \
  --eval-episodes 2048 \
  --eval-envs 64 \
  --eval-seed 990001 \
  --save-every-updates 40 \
  --log-every-updates 5 \
  --bf16 \
  --compile \
  --cudagraph \
  --save-dir "${SAVE_DIR}" \
  "${@:2}"
