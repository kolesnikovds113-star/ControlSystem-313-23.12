#!/usr/bin/env bash
set -eu
printf 'CPU: '; taskset -pc $$
for p in /sys/class/net/*; do
  [[ -e "$p/device" && $(cat "$p/type") == 1 ]] || continue
  printf '%-14s ' "${p##*/}"
  for k in carrier speed duplex; do
    v=$(cat "$p/$k" 2>/dev/null) || v='n/a'
    printf '%s=%s ' "$k" "$v"
  done
  printf '\n'
done
