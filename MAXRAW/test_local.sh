#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mode=${1:-sequential}; seconds=${2:-2}
[[ $mode == sequential ]] && [[ $seconds =~ ^[1-9][0-9]{0,2}$ ]] && ((seconds<=600)) || { echo 'Usage: bash test_local.sh sequential 1..600'; exit 2; }
make -s sim_timed
mkdir -p results
out=$(mktemp -d "results/sim_${mode}_XXXXXX")
export FAST_SIM_DIR=$(mktemp -d /tmp/fast-sim.XXXXXX) CS_SECONDS=$seconds CS_ORDER=$mode
pids=(); cleanup(){ for p in "${pids[@]}"; do kill "$p" 2>/dev/null || true; done; rm -rf -- "$FAST_SIM_DIR"; }; trap cleanup EXIT; trap 'exit 130' INT TERM
run=$(( 1 + RANDOM*32768 + RANDOM )); args=(--nodes 3 --interface sim --size 1000 --run "$run" --spin-batch 8 --idle-ms 30000)
mapfile -t cpus < <(python3 -c 'import os; print(*sorted(os.sched_getaffinity(0)),sep="\n")')
for i in 3 2 1; do
  echo "UNIX_SIMULATION (not AF_PACKET) order=$mode" > "$out/node$i.log"
  ./sim_timed "${args[@]}" --id "$i" --cpu "${cpus[$(((i-1)%${#cpus[@]}))]}" --output "$out/node$i.bin" >>"$out/node$i.log" 2>&1 & pids+=("$!")
  for ((k=0;k<200;k++)); do grep -q '^READY node' "$out/node$i.log" && break; sleep .025; done
  grep -q '^READY node' "$out/node$i.log" || { cat "$out/node$i.log"; exit 1; }
done
status=0; for p in "${pids[@]}"; do wait "$p" || status=1; done; pids=()
for i in 1 2 3; do cat "$out/node$i.log"; done
((status==0)) || exit 1
python3 tools/verify_timed.py "$out" 3 "$seconds"
echo "RESULTS: $out"
