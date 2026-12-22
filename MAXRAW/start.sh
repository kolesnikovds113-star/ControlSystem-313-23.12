#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $# -ge 3 && $# -le 5 ]] || { echo 'Usage: sudo bash start.sh NODE RUN SECONDS [base|ring|bypass|fast|lpi] [INTERFACE]'; exit 2; }
node=$1; run=$2; seconds=$3; profile=${4:-fast}
export RAW_IFACE=${5:-${RAW_IFACE:-enp1s0f0}} CS_RX_RING=0 CS_LPI_OFF=0
bypass=0
case "$profile" in
 base) ;;
 ring) CS_RX_RING=1;;
 bypass) bypass=1;;
 fast) CS_RX_RING=1; bypass=1;;
 lpi) CS_RX_RING=1; bypass=1; CS_LPI_OFF=1;;
 *) echo 'Unknown profile'; exit 2;;
esac
export CS_PROFILE="$profile"
printf 'MAXRAW profile=%s interface=%s\n' "$profile" "$RAW_IFACE"
exec bash go.sh "$node" "$run" "$seconds" sequential "$bypass"
