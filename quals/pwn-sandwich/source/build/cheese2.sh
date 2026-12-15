#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich-cheese2
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -Wextra -I common build/cheese2.c -o $OUT/cheese2
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mk-main.sh \
	/work/build/out/cheese2 /work/build/init-cheese2 $OUT/initramfs-cheese2.cpio.gz >/dev/null
rm -f "$SHM" $OUT/cheese2-coproc.log $OUT/cheese2-main.log
CO=0; trap 'kill $CO 2>/dev/null || true' EXIT
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic -kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem > $OUT/cheese2-coproc.log 2>&1 & CO=$!
timeout 1500 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -no-reboot -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd $OUT/initramfs-cheese2.cpio.gz -append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem > $OUT/cheese2-main.log 2>&1 || true
echo "=== cheese2 ==="; grep -aE 'CHEESE2:|BUG:|Oops|general protection|unable to handle' $OUT/cheese2-main.log || tail -20 $OUT/cheese2-main.log
