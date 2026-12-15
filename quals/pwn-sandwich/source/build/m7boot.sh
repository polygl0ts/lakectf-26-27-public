#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; SHM=/dev/shm/sandwich; N="${1:-5}"; pass=0
for run in $(seq 1 "$N"); do
	rm -f "$SHM" $OUT/coproc.log $OUT/main.log
	CO=0; MA=0
	qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
		-kernel $OUT/firmware.elf \
		-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
		> $OUT/coproc.log 2>&1 & CO=$!
	timeout 600 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -no-reboot -M q35 -smp 1 -m 512 -nographic \
		-kernel $OUT/bzImage -initrd $OUT/initramfs-main.cpio.gz -append "console=ttyS0 panic=-1" \
		-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
		> $OUT/main.log 2>&1 || true
	kill $CO 2>/dev/null || true; wait 2>/dev/null || true
	if grep -q "GATE=root" $OUT/main.log; then pass=$((pass+1)); echo "run $run: PASS"; else echo "run $run: FAIL"; fi
done
echo "RELIABILITY: $pass/$N"
