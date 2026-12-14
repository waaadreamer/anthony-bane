#!/usr/bin/env bash
set -euo pipefail

OUT_DIR=$1
ARM1=$2
ARM2=$3
ARM3=$4
N_ENVS=${5:-128}
WAVE_COUNT=${6:-2}

mkdir -p "$OUT_DIR/logs"

launch_one() {
  local pod=$1 gpu=$2 ch=$3 arm=$4 ws=$5
  local out_j="$OUT_DIR/${ch}_${arm}_w${ws}.json"
  local log_f="$OUT_DIR/logs/${ch}_${arm}_w${ws}.log"
  KUBECONFIG=/mnt/vepfs/base/infra/.kube/aliconfig kubectl exec "wangzeyuan-rw20k-${pod}-2611011840-master-0" -- bash -c "
    cd /mnt/vepfs/base2/wangzeyuan/sts2_sim/anthony-bane-v4
    nohup env CUDA_VISIBLE_DEVICES=${gpu} /home/wangzeyuan/miniconda3/envs/embodied/bin/python scripts/bench_mcts_v4.py \
      --char ${ch} --arm ${arm} --n-envs ${N_ENVS} --wave-start ${ws} --wave-count 1 --out-json ${out_j} \
      > ${log_f} 2>&1 < /dev/null &
  "
}

launch_two_seq() {
  local pod=$1 gpu=$2 ch=$3 arm=$4
  local out0="$OUT_DIR/${ch}_${arm}_w0.json"
  local out1="$OUT_DIR/${ch}_${arm}_w1.json"
  local log_f="$OUT_DIR/logs/${ch}_${arm}_w01.log"
  KUBECONFIG=/mnt/vepfs/base/infra/.kube/aliconfig kubectl exec "wangzeyuan-rw20k-${pod}-2611011840-master-0" -- bash -c "
    cd /mnt/vepfs/base2/wangzeyuan/sts2_sim/anthony-bane-v4
    nohup bash -c '
      CUDA_VISIBLE_DEVICES=${gpu} /home/wangzeyuan/miniconda3/envs/embodied/bin/python scripts/bench_mcts_v4.py --char ${ch} --arm ${arm} --n-envs ${N_ENVS} --wave-start 0 --wave-count 1 --out-json ${out0} &&
      CUDA_VISIBLE_DEVICES=${gpu} /home/wangzeyuan/miniconda3/envs/embodied/bin/python scripts/bench_mcts_v4.py --char ${ch} --arm ${arm} --n-envs ${N_ENVS} --wave-start 1 --wave-count 1 --out-json ${out1}
    ' > ${log_f} 2>&1 < /dev/null &
  "
}

# Arm 1: 12 GPUs (a00 0..7 + a01 0..3)
launch_one a00 0 defect      "$ARM1" 0
launch_one a00 1 defect      "$ARM1" 1
launch_one a00 2 ironclad    "$ARM1" 0
launch_one a00 3 ironclad    "$ARM1" 1
launch_one a00 4 silent      "$ARM1" 0
launch_one a00 5 silent      "$ARM1" 1
launch_one a00 6 regent      "$ARM1" 0
launch_one a00 7 regent      "$ARM1" 1
launch_one a01 0 necrobinder "$ARM1" 0
launch_one a01 1 necrobinder "$ARM1" 1
launch_one a01 2 fool        "$ARM1" 0
launch_one a01 3 fool        "$ARM1" 1

# Arm 2: 12 GPUs (a01 4..7 + a02 0..7)
launch_one a01 4 defect      "$ARM2" 0
launch_one a01 5 defect      "$ARM2" 1
launch_one a01 6 ironclad    "$ARM2" 0
launch_one a01 7 ironclad    "$ARM2" 1
launch_one a02 0 silent      "$ARM2" 0
launch_one a02 1 silent      "$ARM2" 1
launch_one a02 2 regent      "$ARM2" 0
launch_one a02 3 regent      "$ARM2" 1
launch_one a02 4 necrobinder "$ARM2" 0
launch_one a02 5 necrobinder "$ARM2" 1
launch_one a02 6 fool        "$ARM2" 0
launch_one a02 7 fool        "$ARM2" 1

# Arm 3: 8 GPUs (a15 0..7: 2 GPUs each for slowest silent & defect, 1 GPU each for other 4)
launch_one     a15 0 silent      "$ARM3" 0
launch_one     a15 1 silent      "$ARM3" 1
launch_one     a15 2 defect      "$ARM3" 0
launch_one     a15 3 defect      "$ARM3" 1
launch_two_seq a15 4 ironclad    "$ARM3"
launch_two_seq a15 5 regent      "$ARM3"
launch_two_seq a15 6 necrobinder "$ARM3"
launch_two_seq a15 7 fool        "$ARM3"

echo "Launched 32 GPU shards -> $OUT_DIR ($ARM1 | $ARM2 | $ARM3)"
