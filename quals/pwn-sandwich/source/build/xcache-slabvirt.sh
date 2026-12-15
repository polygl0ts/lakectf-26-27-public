#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
N="${1:-1}"
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sandwich-xcsv
SRC=$OUT/linux-7.2.13-slabvirt

echo "[sv] configuring + building SLAB_VIRTUAL kernel"
docker run --rm -v "$PWD":/work -w /work $IMG bash -c "
set -e
cd /work/$SRC
make x86_64_defconfig >/dev/null
./scripts/kconfig/merge_config.sh -m -O . .config /work/build/kernel.config /work/build/kernel-slabvirt.config >/dev/null
make olddefconfig >/dev/null
echo -n '[sv] CONFIG_SLAB_VIRTUAL='; grep -E '^CONFIG_SLAB_VIRTUAL=' .config || { echo 'NOT SET - aborting'; exit 3; }
echo -n '[sv] SPLIT_VARSIZE='; grep -E 'KMALLOC_SPLIT_VARSIZE' .config || true
echo -n '[sv] SLAB_MERGE_DEFAULT='; grep -E 'SLAB_MERGE_DEFAULT' .config || true
make -j\$(nproc) bzImage
make -j\$(nproc) modules_prepare
cp vmlinux.symvers Module.symvers
cp arch/x86/boot/bzImage /work/$OUT/bzImage-slabvirt
"
echo "[sv] building npu.ko against SLAB_VIRTUAL kernel"
docker run --rm -v "$PWD":/work -w /work $IMG bash -c "
set -e
make -C /work/$SRC M=/work/kernel/npu modules >/dev/null
cp /work/kernel/npu/npu.ko /work/$OUT/npu-slabvirt.ko
"
echo "[sv] building probe + firmware"
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mkpayload.sh solve/payload.c solve/payload_blob.h payload_blob >/dev/null
docker run --rm -v "$PWD":/work -w /work $IMG gcc -static -O2 -Wall -I common -I solve build/xcache.c -o $OUT/xcache
bash build/build-firmware.sh >/dev/null

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
STAGE=$(mktemp -d); chmod 0755 $STAGE; mkdir -p $STAGE/proc $STAGE/sys $STAGE/dev $STAGE/tmp $STAGE/bin
chmod 1777 $STAGE/tmp
cp /usr/bin/busybox $STAGE/bin/
for a in sh mount insmod poweroff cat ls grep dmesg echo; do ln -sf busybox $STAGE/bin/$a; done
cp /work/build/out/npu-slabvirt.ko $STAGE/npu.ko
cp /work/build/out/xcache  $STAGE/app
cp /work/build/init-xcache $STAGE/init
chmod +x $STAGE/init $STAGE/app
(cd $STAGE && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initramfs-xcsv.cpio.gz'

land=0; nocross=0; pfail=0; other=0
for i in $(seq 1 "$N"); do
  rm -f "$SHM" $OUT/xcsv-coproc.log $OUT/xcsv-main.log
  CO=0
  qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
    -kernel $OUT/firmware.elf \
    -object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
    > $OUT/xcsv-coproc.log 2>&1 & CO=$!
  timeout 900 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 1 -m 2048 -nographic \
    -kernel $OUT/bzImage-slabvirt -initrd $OUT/initramfs-xcsv.cpio.gz -append "console=ttyS0 panic=-1" \
    -object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
    > $OUT/xcsv-main.log 2>&1 || true
  kill $CO 2>/dev/null || true
  v=$(grep -aoE 'XCACHE: (LANDED|NO-CROSS|PRIMITIVE-FAIL)[^\n]*' $OUT/xcsv-main.log | tail -1 || true)
  case "$v" in
    XCACHE:\ LANDED*)         land=$((land+1));    tag="LANDED" ;;
    XCACHE:\ NO-CROSS*)       nocross=$((nocross+1)); tag="NO-CROSS" ;;
    XCACHE:\ PRIMITIVE-FAIL*) pfail=$((pfail+1));  tag="PRIMITIVE-FAIL" ;;
    *)                        other=$((other+1));  tag="??? (see xcsv-main.log)" ;;
  esac
  echo "run $i: $tag"
done
echo "SUMMARY(SLAB_VIRTUAL): LANDED=$land NO-CROSS=$nocross PRIMITIVE-FAIL=$pfail OTHER=$other  (of $N)"
