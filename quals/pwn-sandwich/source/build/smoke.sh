#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out
IMG=sandwich-kbuild
SHM=/dev/shm/sandwich

echo "[smoke] compile hoststub + initramfs images"
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -I common build/hoststub.c -o $OUT/hoststub
docker run --rm -v "$PWD":/work -w /work $IMG \
	bash build/mkinitramfs.sh $OUT/hoststub $OUT/initramfs-main.cpio.gz
bash build/build-firmware.sh

rm -f "$SHM" $OUT/coproc.log $OUT/main.log
CO=0; MA=0
trap 'kill $CO $MA 2>/dev/null || true' EXIT

echo "[smoke] boot coproc (aarch64)"
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
	-kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem \
	> $OUT/coproc.log 2>&1 &
CO=$!

echo "[smoke] boot main (x86-64, kvm)"
qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd $OUT/initramfs-main.cpio.gz \
	-append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M \
	-device ivshmem-plain,memdev=ivshmem \
	> $OUT/main.log 2>&1 &
MA=$!

ok=0
for i in $(seq 1 240); do
	grep -q "STUB: DONE all-ok" $OUT/main.log 2>/dev/null && { ok=1; break; }
	kill -0 $MA 2>/dev/null || break
	sleep 1
done

echo "=== coproc.log (tail) ==="; tail -15 $OUT/coproc.log || true
echo "=== main.log (tail) ==="; tail -25 $OUT/main.log || true
[ $ok -eq 1 ] && echo "SMOKE: PASS" || { echo "SMOKE: FAIL"; exit 1; }
