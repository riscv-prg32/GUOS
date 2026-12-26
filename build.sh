#!/usr/bin/env bash
# Build dist/prg32-os-esp32p4.prg32. Needs a PRG32 checkout (../PRG32 or
# PRG32_REPO) and the ESP-IDF RISC-V toolchain on the PATH.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
sdk="$(cd "${PRG32_REPO:-$here/../PRG32}" && pwd)"
grep -q '"cart_icon"' "$sdk/prg32/abi/prg32_abi.json" || { echo "PRG32-OS needs a PRG32 checkout with ABI 1.22: set PRG32_REPO" >&2; exit 1; }
mkdir -p "$here/build" "$here/dist"
features=()
for f in audio saves read_key read_mouse key_modifiers sd_files sd_carts web cart_icon; do features+=(--required-feature "$f"); done
# "esp32c6" is the SDK's name for the one RISC-V cartridge format that both
# boards load; the ESP32-P4 has no architecture name of its own.
# The SDK's own flags, and -msave-restore, which it has no option for: the
# difference decides whether PRG32-OS fits.
riscv32-esp-elf-gcc -std=c99 -ffreestanding -fno-builtin -Os -msave-restore -mtune=size -fno-tree-forwprop \
  -mcmodel=medany -msmall-data-limit=0 -fno-jump-tables -fno-tree-switch-conversion \
  -march=rv32imc_zicsr_zifencei -mabi=ilp32 -Wall -Wextra -Wno-unused-function \
  -I "$sdk/components/prg32/include" -I "$sdk/components/prg32_audio/include" -I "$sdk/main" \
  -S "$here/src/prg32os.c" -o "$here/build/prg32os.S"
cd "$sdk"
python3 -m prg32 cartridge build "$here/build/prg32os.S" --portable --entry-prefix prg32os --name PRG32-OS \
  --architecture esp32c6 --cart-ram-kib 128 "${features[@]}" \
  --build-dir "$here/build" --out "$here/build/prg32os-core.prg32"
python3 -m prg32 store attach-metadata "$here/build/prg32os-core.prg32" --architecture esp32c6 \
  --metadata "$here/metadata.json" --colophon "$here/colophon.json" \
  --icon "$here/assets/icon.png" --screenshot "$here/assets/screenshot.png" \
  --out "$here/dist/prg32-os-esp32p4.prg32"
python3 -m prg32 cartridge summary "$here/dist/prg32-os-esp32p4.prg32"
