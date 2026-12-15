#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkpayload.sh solve/payload.c solve/payload_blob.h payload_blob >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -I common -I solve build/coexp.c -o $OUT/coexp
bash build/build-firmware.sh
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkinitramfs.sh $OUT/coexp   $OUT/initramfs-main.cpio.gz   >/dev/null
rm -f "$SHM" $OUT/coproc.log $OUT/main.log
CO=0; MA=0; trap 'kill $CO $MA 2>/dev/null || true' EXIT
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
	-kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/coproc.log 2>&1 & CO=$!
qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd $OUT/initramfs-main.cpio.gz -append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/main.log 2>&1 & MA=$!
ok=0
for i in $(seq 1 240); do
	grep -q "COEXP: payload status=" $OUT/main.log 2>/dev/null && { ok=1; break; }
	kill -0 $MA 2>/dev/null || break
	sleep 1
done
echo "=== main.log (tail) ==="; grep -aE 'COEXP:' $OUT/main.log || tail -10 $OUT/main.log
grep -q "PWNED" $OUT/main.log && echo "M5: PASS" || { echo "M5: FAIL"; exit 1; }
