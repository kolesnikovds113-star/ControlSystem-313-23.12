#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $# == 4 ]] || { echo 'Usage: sudo bash cycles.sh ID RUN ITERATIONS CPU'; exit 2; }
id=$1; run=$2; iterations=$3; cpu=$4
[[ $id =~ ^[123]$ && $run =~ ^[1-9][0-9]{0,9}$ && $iterations =~ ^[1-9][0-9]{0,6}$ && $cpu =~ ^(0|[1-9][0-9]{0,3})$ ]] && ((run<=4294967295 && iterations<=1000000 && cpu<=1023)) || { echo 'Invalid arguments'; exit 2; }
iface=${RAW_IFACE:-enp1s0f0}; size=${CS_SIZE:-1000}
[[ $size =~ ^[1-9][0-9]{3,4}$ ]] && ((size>=1000 && size<=50000)) || { echo 'Invalid CS_SIZE'; exit 2; }
[[ -x raw_cycles ]] || { echo 'Run make first'; exit 2; }
./raw_probe "$iface"
out="results/cycles_${run}"; mkdir -p "$out"
mkdir "$out/node$id.guard" 2>/dev/null || { echo 'Use a new run ID'; exit 2; }
[[ ! -e "$out/node$id.csv" && ! -e "$out/node$id.log" ]] || { echo 'Refusing to overwrite results'; exit 2; }
{
 printf 'RAW_PHYSICAL run=%s id=%s interface=%s iterations=%s size=%s cpu=%s EtherType=0x88B6\n' "$run" "$id" "$iface" "$iterations" "$size" "$cpu"
 ./raw_cycles --id "$id" --nodes 3 --interface "$iface" --size "$size" --run "$run" --iterations "$iterations" --cpu "$cpu" --idle-ms 180000 --output "$out/node$id.csv"
 if command -v python3 >/dev/null; then python3 tools/report.py local "$out/node$id.csv" --id "$id" --nodes 3 --iterations "$iterations" --run "$run" --size "$size"; fi
} 2>&1 | tee "$out/node$id.log"
