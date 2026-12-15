#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkpayload.sh solve/payload.c solve/payload_blob.h payload_blob >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall -I common -I solve solve/exploit.c -o $OUT/exploit
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall userspace/launch.c -o $OUT/launch
docker run --rm -v "$PWD":/work -w /work $IMG bash build/build-module.sh >/dev/null
bash build/build-firmware.sh
docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
STAGE=$(mktemp -d); chmod 0755 $STAGE; mkdir -p $STAGE/proc $STAGE/sys $STAGE/dev $STAGE/tmp $STAGE/bin
chmod 1777 $STAGE/tmp
cp /usr/bin/busybox $STAGE/bin/
for a in sh mount insmod poweroff cat ls grep dmesg echo chmod chown mkdir cp; do ln -sf busybox $STAGE/bin/$a; done
cp /work/build/out/npu.ko $STAGE/npu.ko
cp /work/build/out/launch  $STAGE/launch
cp /work/build/out/exploit $STAGE/app
cp /work/build/init-m7     $STAGE/init
chmod +x $STAGE/init $STAGE/launch $STAGE/app
(cd $STAGE && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initramfs-main.cpio.gz'
rm -f "$SHM" $OUT/coproc.log $OUT/main.log
CO=0; trap 'kill $CO 2>/dev/null || true' EXIT
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
	-kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/coproc.log 2>&1 & CO=$!
timeout 1800 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd $OUT/initramfs-main.cpio.gz -append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/main.log 2>&1 || true
echo "=== main.log (exploit output) ==="; grep -aE '\[\*\]|GATE=|FLAG|exploit:|M7:|BUG:|Oops|panic' $OUT/main.log || tail -20 $OUT/main.log
grep -q "GATE=root" $OUT/main.log && echo "M7: PASS" || { echo "M7: FAIL"; exit 1; }
