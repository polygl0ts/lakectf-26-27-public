#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=sandwich-kbuild
OUT=build/out

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
  aarch64-linux-gnu-gcc -ffreestanding -nostdlib -nostartfiles -static -no-pie \
    -fno-pic -fno-pie -fno-builtin -fno-stack-protector -mgeneral-regs-only \
    -O2 -Wall -Wextra -I common -T firmware/fw.ld \
    firmware/start.S firmware/firmware.c -o build/out/firmware.elf || exit 1
  keep=$(aarch64-linux-gnu-nm --defined-only build/out/firmware.elf \
         | while read -r a t n; do case $t in T|t) printf " -K %s" "$n";; esac; done)
  aarch64-linux-gnu-strip $keep build/out/firmware.elf' \
  2>&1 | grep -v "RWX permissions\|build-id ignored" || true

echo "[firmware] -> $OUT/firmware.elf"
