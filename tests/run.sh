#!/usr/bin/env sh
# Host tests: the scripted run and a random-input fuzz, under sanitizers.
# Usage: tests/run.sh [directory for PPM screens]
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
sdk=${PRG32_REPO:-$root/../PRG32}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined \
  -fno-sanitize-recover=undefined -I"$sdk/components/prg32/include" \
  -I"$sdk/components/prg32_audio/include" -o "$tmp/host" "$root/tests/host/host.c"
# Independent runs, side by side; each must pass.
"$tmp/host" test "$@" & jobs=$!
for seed in 1 2 3 4; do "$tmp/host" fuzz 15000 "$seed" & jobs="$jobs $!"; done
status=0
for j in $jobs; do wait "$j" || status=1; done
exit $status
