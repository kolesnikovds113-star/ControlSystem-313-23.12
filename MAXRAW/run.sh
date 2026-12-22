#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $# == 4 || $# == 5 || $# == 6 ]] || { echo 'Usage: sudo bash run.sh ID RUN SECONDS CPU [sequential] [0|1]'; exit 2; }
id=$1; run=$2; seconds=$3; cpu=$4; order=${5:-sequential}; bypass=${6:-0}
[[ $order == sequential ]] && [[ $bypass == 0 || $bypass == 1 ]] || { echo "Invalid mode"; exit 2; }
export CS_ORDER="$order" CS_QDISC_BYPASS="$bypass"
ring=${CS_RX_RING:-0}; [[ $ring == 0 || $ring == 1 ]] || { echo "Invalid CS_RX_RING"; exit 2; }; export CS_RX_RING="$ring"
[[ $id =~ ^[123]$ && $run =~ ^[1-9][0-9]{0,9}$ && $seconds =~ ^[1-9][0-9]{0,2}$ && $cpu =~ ^(0|[1-9][0-9]{0,3})$ ]] && ((run<=4294967295 && seconds<=600 && cpu<=1023)) || { echo 'Invalid arguments'; exit 2; }
iface=${RAW_IFACE:-enp1s0f0}; size=${CS_SIZE:-1000}
[[ $size =~ ^[1-9][0-9]{3,4}$ ]] && ((size>=1000 && size<=50000)) || { echo 'Invalid CS_SIZE'; exit 2; }
[[ -x raw_timed ]] || { echo 'Run make first'; exit 2; }
./raw_probe "$iface"
out="results/raw_${run}"; mkdir -p "$out"
mkdir "$out/node$id.guard" 2>/dev/null || { echo 'Use a new run ID'; exit 2; }
[[ ! -e "$out/node$id.bin" && ! -e "$out/node$id.log" ]] || { echo 'Refusing to overwrite results'; exit 2; }
exec python3 tools/capture.py "$out/node$id.log" "$id" "$run" "$seconds" "$cpu" "$iface" "$size" "$order" "$bypass" "$ring"
