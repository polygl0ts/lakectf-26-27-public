#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich-sv
SRC=$OUT/linux-7.2.13-slabvirt
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkpayload.sh solve/payload.c solve/payload_blob.h payload_blob >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall -I common -I solve solve/exploit.c -o $OUT/exploit
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall userspace/launch.c -o $OUT/launch
docker run --rm -v "$PWD":/work -w /work $IMG bash -c "make -C /work/$SRC M=/work/kernel/npu modules >/dev/null && cp /work/kernel/npu/npu.ko /work/$OUT/npu-slabvirt.ko"
bash build/build-firmware.sh >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
STAGE=$(mktemp -d); chmod 0755 $STAGE; mkdir -p $STAGE/proc $STAGE/sys $STAGE/dev $STAGE/tmp $STAGE/bin
chmod 1777 $STAGE/tmp
cp /usr/bin/busybox $STAGE/bin/
for a in sh mount insmod poweroff cat ls grep dmesg echo chmod chown mkdir cp; do ln -sf busybox $STAGE/bin/$a; done
cp /work/build/out/npu-slabvirt.ko $STAGE/npu.ko
cp /work/build/out/launch  $STAGE/launch
cp /work/build/out/exploit $STAGE/app
cp /work/build/init-m7     $STAGE/init
chmod +x $STAGE/init $STAGE/launch $STAGE/app
(cd $STAGE && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initramfs-sv.cpio.gz'
rm -f "$SHM" $OUT/sv-coproc.log $OUT/sv-main.log
CO=0; trap 'kill $CO 2>/dev/null || true' EXIT
qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic -kernel $OUT/firmware.elf \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/sv-coproc.log 2>&1 & CO=$!
timeout 1800 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 2048 -nographic \
	-kernel $OUT/bzImage-slabvirt -initrd $OUT/initramfs-sv.cpio.gz -append "console=ttyS0 panic=-1" \
	-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
	> $OUT/sv-main.log 2>&1 || true
echo "=== sv-main.log ==="; grep -aE '\[\*\]|GATE=|FLAG|exploit:|M7:|BUG:|Oops|panic|unable to handle' $OUT/sv-main.log || tail -20 $OUT/sv-main.log
grep -q "GATE=root" $OUT/sv-main.log && echo "M7-SLABVIRT: PASS" || echo "M7-SLABVIRT: FAIL"
