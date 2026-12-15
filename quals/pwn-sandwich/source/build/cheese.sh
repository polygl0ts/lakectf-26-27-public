#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich-cheese
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -Wextra -I common build/cheese.c -o $OUT/cheese
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mk-main.sh \
	/work/build/out/cheese /work/build/init-cheese $OUT/initramfs-cheese.cpio.gz >/dev/null
rm -f "$SHM" $OUT/cheese-coproc.log $OUT/cheese-main.log
CO=0; trap 'kill $CO 2>/dev/null || true' EXIT
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic -kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem > $OUT/cheese-coproc.log 2>&1 & CO=$!
timeout 600 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -no-reboot -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd $OUT/initramfs-cheese.cpio.gz -append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem > $OUT/cheese-main.log 2>&1 || true
echo "=== cheese ==="; grep -aE 'CHEESE:|BUG:|Oops|general protection|unable to handle' $OUT/cheese-main.log || tail -20 $OUT/cheese-main.log
