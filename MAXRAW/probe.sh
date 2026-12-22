#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
exec ./raw_probe "${1:-enp1s0f0}"
