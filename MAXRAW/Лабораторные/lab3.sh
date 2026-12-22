#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-check}
need(){ for x in "$@"; do command -v "$x" >/dev/null || { echo "Missing $x; ask administrator to install tools" >&2; return 2; }; done; }
newout(){ mkdir -p results/Лабораторные/ЛР3; out=$(mktemp -d "${PWD}/results/Лабораторные/ЛР3/$mode.XXXXXX"); echo "Results: $out"; }
build(){ make raw_cycles; g++ -std=c++17 -O0 -g -Wall -Wextra -Wpedantic -DCS_RAW -DCS_DEBUG_CRASH -I. main.cpp controller.cpp statistics.cpp config.cpp packet.cpp runtime.cpp network_raw.cpp Лабораторные/ЛР3/crash_test.cpp -o raw_debug; }
case "$mode" in
 tools) failed=0; for x in g++ make python3 zzuf afl-fuzz afl-clang-fast++ gdb; do if command -v "$x"; then :; else echo "MISSING $x"; failed=1; fi; done; exit "$failed";;
 check) need g++ make python3; newout; build; { make test; python3 Лабораторные/ЛР3/check.py; } 2>&1 | tee "$out/check.log";;
 zzuf) need zzuf timeout g++; n=${2:-100}; [[ $n =~ ^[1-9][0-9]{0,3}$ ]] || exit 2; newout; build;
 seed=Лабораторные/ЛР3/seeds_config/valid.conf; ./raw_debug --check-config "$seed"; ok=0; reject=0; fail=0; changed=0
 printf 'seed,exit,changed\n' > "$out/status.csv"; for ((s=0;s<n;s++)); do
  zzuf -s "$s" -r 0.001:0.038 < "$seed" > "$out/input.conf"; diff=0; if ! cmp -s "$seed" "$out/input.conf"; then diff=1; ((changed+=1)); fi
  rc=0; timeout 2 ./raw_debug --check-config "$out/input.conf" > "$out/last.log" 2>&1 || rc=$?; printf '%s,%s,%s\n' "$s" "$rc" "$diff" >> "$out/status.csv"
  case $rc in 0) ((ok+=1));; 1) ((reject+=1));; *) ((fail+=1)); cp "$out/input.conf" "$out/failure_$s.conf"; cp "$out/last.log" "$out/failure_$s.log";; esac
 done; echo "cases=$n mutated=$changed accepted=$ok rejected=$reject unexpected=$fail" | tee "$out/summary.txt"; ((fail==0 && changed>0));;
 afl) need afl-fuzz afl-clang-fast++; kind=${2:-config}; sec=${3:-30}; [[ $sec =~ ^[1-9][0-9]{0,3}$ ]] || exit 2; newout;
 case "$kind" in config) defs=(-DFUZZ_CONFIG); src=(config.cpp); seeds=Лабораторные/ЛР3/seeds_config;; frame) defs=(); src=(packet.cpp); seeds=Лабораторные/ЛР3/seeds_frame;; *) echo 'Use config or frame'; exit 2;; esac
 afl-clang-fast++ -std=c++17 -O1 -g -DCS_RAW -I. "${defs[@]}" Лабораторные/ЛР3/fuzz.cpp "${src[@]}" -o "$out/target"
 AFL_NO_UI=1 afl-fuzz -i "$seeds" -o "$out/findings" -V "$sec" -t 2000 -- "$out/target" 2>&1 | tee "$out/afl.log"
 find "$out/findings" -name fuzzer_stats -exec cat {} \; | tee "$out/summary.txt"; [[ -s "$out/summary.txt" ]];;
 core) need gdb g++; newout; build; bin="$PWD/raw_debug"; cd "$out"; ulimit -c unlimited; cat /proc/sys/kernel/core_pattern | tee core_pattern.txt || true
 "$bin" --crash-test >crash.log 2>&1 & pid=$!; rc=0; wait "$pid" || rc=$?; echo "PID=$pid exit=$rc" | tee status.txt; [[ $rc == 139 ]] || exit 2
 corefile=$(find . -maxdepth 1 -type f \( -name core -o -name 'core.*' -o -name '*.dmp' \) ! -name core_pattern.txt -print -quit)
 if [[ -z $corefile ]] && command -v coredumpctl >/dev/null; then for i in {1..5}; do if coredumpctl dump "$pid" --output=core.dump >>coredumpctl.log 2>&1 && [[ -s core.dump ]]; then corefile=core.dump; break; fi; sleep 1; done; fi
 if [[ -z $corefile || ! -s $corefile ]]; then echo 'Real core unavailable; check core_pattern / ask administrator. Live GDB is not a core dump.' | tee -a status.txt; exit 2; fi
 gdb -q -batch -ex 'set pagination off' -ex bt "$bin" "$corefile" 2>&1 | tee gdb_bt.txt; grep -q crash_test gdb_bt.txt;;
 *) echo 'Usage: bash Лабораторные/lab3.sh tools|check|zzuf [100]|afl config|frame [30]|core'; exit 2;;
esac
