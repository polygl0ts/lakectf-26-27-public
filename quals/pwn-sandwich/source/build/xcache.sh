#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
N="${1:-1}"
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich-xc

docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkpayload.sh solve/payload.c solve/payload_blob.h payload_blob >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall -I common -I solve build/xcache.c -o $OUT/xcache
docker run --rm -v "$PWD":/work -w /work $IMG bash build/build-module.sh >/dev/null
bash build/build-firmware.sh >/dev/null

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
STAGE=$(mktemp -d); chmod 0755 $STAGE; mkdir -p $STAGE/proc $STAGE/sys $STAGE/dev $STAGE/tmp $STAGE/bin
chmod 1777 $STAGE/tmp
cp /usr/bin/busybox $STAGE/bin/
for a in sh mount insmod poweroff cat ls grep dmesg echo; do ln -sf busybox $STAGE/bin/$a; done
cp /work/build/out/npu.ko $STAGE/npu.ko
cp /work/build/out/xcache  $STAGE/app
cp /work/build/init-xcache $STAGE/init
chmod +x $STAGE/init $STAGE/app
(cd $STAGE && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initramfs-xcache.cpio.gz'

land=0; nocross=0; pfail=0; other=0
for i in $(seq 1 "$N"); do
  rm -f "$SHM" $OUT/xc-coproc.log $OUT/xc-main.log
  CO=0; MA=0
  qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
    -kernel $OUT/firmware.elf \
    -object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
    > $OUT/xc-coproc.log 2>&1 & CO=$!
  timeout 900 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 2048 -nographic \
    -kernel $OUT/bzImage -initrd $OUT/initramfs-xcache.cpio.gz -append "console=ttyS0 panic=-1" \
    -object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
    > $OUT/xc-main.log 2>&1 || true
  kill $CO 2>/dev/null || true
  v=$(grep -aoE 'XCACHE: (LANDED|NO-CROSS|PRIMITIVE-FAIL)[^\n]*' $OUT/xc-main.log | tail -1 || true)
  case "$v" in
    XCACHE:\ LANDED*)        land=$((land+1));    tag="LANDED" ;;
    XCACHE:\ NO-CROSS*)      nocross=$((nocross+1)); tag="NO-CROSS" ;;
    XCACHE:\ PRIMITIVE-FAIL*) pfail=$((pfail+1));  tag="PRIMITIVE-FAIL" ;;
    *)                       other=$((other+1));  tag="??? (see xc-main.log)" ;;
  esac
  echo "run $i: $tag"
done
echo "SUMMARY: LANDED=$land NO-CROSS=$nocross PRIMITIVE-FAIL=$pfail OTHER=$other  (of $N)"
