#!/usr/bin/env bash
# Launch STS2 E2E v4.1 Stage-8: Full v0.115.0 Event-Fix Calibration + Targeted Event-Curriculum B-PPO (32x RTX 5090)
# - Initialized from released v4.1 SOTA (all_6char_a10_e2e_v41_v115_soup_135m_ema.pt: 88.90% 0-ply on rebuilt event-fixed v0.115.0 sim)
# - Warm-initializes untrained entity_emb[1280+62] (ColorfulPhilosophers) from mean of trained events 0..61
# - Targeted 4-bucket training-only event curriculum (p=0.20 -> 0.0 during cooldown):
#     Bucket 1: Act 2 Orobas -> SeaGlass (3x5 cancelable multi-select)
#     Bucket 2: Act 1 Underdocks -> WuppyInTrouble (21) + Wuppy pet combat + Rest Restore (413)
#     Bucket 3: Act 2 FoulPotion -> FakeMerchant (57) + FakeShop Fight (414) + FakeMerchantsRug
#     Bucket 4: Act 2 Hive -> ColorfulPhilosophers (62)
# - Strict Critic Protection: masks vf_loss & aux_hp_loss on BOTH was_hard_seed and was_event_curric
# - Deadlock-breaker: eps=0.30 -> 0.0 uniform mixture ONLY on Wuppy(21) and FakeShop+FoulPotion(120)
# - Event-delta-weighted 32-GPU allocation: defect(6), ironclad(7), silent(5), regent(4), necrobinder(4), fool(6)
# - WSD 250M steps (~3.8h, Upd 954): 180M explore -> 70M cosine cooldown (lr 8e-6->1e-6, hs 0.35->0.0, evc 0.20->0.0, eps 0.30->0.0)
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
MASTER_PORT="${MASTER_PORT:-29689}"
RUN_NAME="${RUN_NAME:-e2e_v41_stage8_v115_event_cal_135m_6char}"
SAVE_DIR="${SAVE_DIR:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/${RUN_NAME}}"
INIT_CKPT="${INIT_CKPT:-/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v40_stage6_v115_eval/release/all_6char_a10_e2e_v41_v115_soup_135m_ema.pt}"

TOTAL_STEPS="${TOTAL_STEPS:-250000000}"
COOLDOWN_STEPS="${COOLDOWN_STEPS:-70000000}"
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
  --char-rank-counts "6,7,5,4,4,6" \
  --ascension 10 \
  --map-dag-v32 \
  --allow-cross-class \
  --init-ckpt "${INIT_CKPT}" \
  --init-event62-emb \
  --resume auto \
  --n-envs "${N_ENVS}" \
  --rollout-steps "${ROLLOUT_STEPS}" \
  --microbatch-size "${MICROBATCH}" \
  --ppo-epochs "${PPO_EPOCHS}" \
  --total-steps "${TOTAL_STEPS}" \
  --optimizer muon \
  --schedule-mode wsd \
  --batch-stages "262144" \
  --lr-stages "8.0e-6" \
  --min-lr 1.0e-6 \
  --cooldown-steps "${COOLDOWN_STEPS}" \
  --lr-warmup-updates 25 \
  --critic-warmup-updates 10 \
  --vf-coef 0.25 \
  --hard-seed-prob 0.35 \
  --hard-seed-unlock-wr 0.0 \
  --hard-seed-retries 2 \
  --hard-seed-boundary-retries 6 \
  --hard-seed-cooldown-end 0.0 \
  --hard-seed-protect-critic \
  --hard-seed-separate-norm \
  --event-curric-prob 0.20 \
  --event-curric-cooldown-end 0.0 \
  --event-curric-explore-eps 0.30 \
  --dense-reward-shaping \
  --dense-reward-unlock-wr 0.0 \
  --alpha-mile-start 0.0 \
  --alpha-mile-min 0.0 \
  --alpha-mile-warmup-updates 0 \
  --combat-practice-prob 0.0 \
  --lethal-assist-prob 0.0 \
  --priv-dropout 0.50 \
  --ent-coef-combat 0.0004 \
  --ent-coef-macro 0.0018 \
  --ent-min-scale 0.20 \
  --macro-pg-weight 1.5 \
  --ema-decay 0.998 \
  --eval-ema \
  --eval-every-updates 50 \
  --eval-episodes 2048 \
  --eval-envs 64 \
  --eval-seed 990001 \
  --save-every-updates 20 \
  --log-every-updates 5 \
  --bf16 \
  --compile \
  --cudagraph \
  --save-dir "${SAVE_DIR}" \
  "${@:2}"
