#!/usr/bin/env bash
# Read-only; no changes to any link.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p results/diagnostics
out=$(mktemp results/diagnostics/host.XXXXXX)
{
 date -Is; hostname; uname -a; taskset -pc $$; ip -br link || true
 for p in /sys/class/net/*; do
   [[ -e "$p/device" && $(cat "$p/type") == 1 ]] || continue
   iface=${p##*/}; echo "==== $iface ===="
   for k in address operstate carrier speed duplex mtu; do printf '%s: ' "$k"; cat "$p/$k" 2>/dev/null || echo unavailable; done
   if command -v ethtool >/dev/null; then
     for flag in -i '' -c --show-eee; do
       if [[ -z $flag ]]; then ethtool "$iface" || true; else ethtool "$flag" "$iface" || true; fi
     done
   fi
   for k in rx_errors rx_dropped rx_crc_errors tx_errors tx_dropped; do printf '%s: ' "$k"; cat "$p/statistics/$k" 2>/dev/null || echo unavailable; done
 done
} 2>&1 | tee "$out"
echo "Saved $out"
