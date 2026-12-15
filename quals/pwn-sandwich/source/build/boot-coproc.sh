#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; SHM=/dev/shm/sandwich
bash build/build-firmware.sh
rm -f "$SHM"
truncate -s 16M "$SHM"
timeout 8 qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
  -kernel $OUT/firmware.elf \
  -object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
  -device ivshmem-plain,memdev=ivshmem 2>&1 | grep -aE '\[fw\]|fatal|abort' | head -20 || true
rm -f "$SHM"
