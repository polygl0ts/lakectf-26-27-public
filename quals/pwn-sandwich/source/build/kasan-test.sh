#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild; SHM=/dev/shm/sw-kasan

boot_main() {
	rm -f "$SHM" $OUT/coproc.log $OUT/kmain.log
	qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
		-kernel $OUT/firmware.elf \
		-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
		> $OUT/coproc.log 2>&1 & local CO=$!
	timeout 400 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -M q35 -smp 2 -m 1024 -nographic \
		-kernel $OUT/bzImage.kasan -initrd "$1" -append "console=ttyS0 panic=-1" \
		-object memory-backend-file,id=ivshmem,share=on,mem-path=$SHM,size=16M -device ivshmem-plain,memdev=ivshmem \
		> $OUT/kmain.log 2>&1 || true
	kill $CO 2>/dev/null || true; wait 2>/dev/null || true
}

bash build/build-firmware.sh

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
S=$(mktemp -d); chmod 0755 $S; mkdir -p $S/proc $S/sys $S/dev $S/bin
cp /usr/bin/busybox $S/bin/; for a in sh mount insmod poweroff cat echo; do ln -sf busybox $S/bin/$a; done
cp /work/build/out/npu.ko.kasan $S/npu.ko; cp /work/build/out/drvtest $S/app
printf "#!/bin/sh\nmount -t proc proc /proc\nmount -t sysfs sysfs /sys\nmount -t devtmpfs dev /dev\ninsmod /npu.ko\n/app\npoweroff -f\n" > $S/init; chmod +x $S/init $S/app
(cd $S && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initrd-kasan-honest.cpio.gz'
boot_main "$OUT/initrd-kasan-honest.cpio.gz"
echo "=== HONEST under KASAN ==="; grep -aE 'DRVTEST:|KASAN|BUG|use-after-free|Oops' $OUT/kmain.log | head || true
H_OK=0
if grep -q "DRVTEST: PASS" $OUT/kmain.log && ! grep -qiE 'KASAN|use-after-free' $OUT/kmain.log; then H_OK=1; fi

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
S=$(mktemp -d); chmod 0755 $S; mkdir -p $S/proc $S/sys $S/dev $S/tmp $S/bin; chmod 1777 $S/tmp
cp /usr/bin/busybox $S/bin/; for a in sh mount insmod poweroff cat echo chmod chown cp; do ln -sf busybox $S/bin/$a; done
cp /work/build/out/npu.ko.kasan $S/npu.ko; cp /work/build/out/launch $S/launch; cp /work/build/out/exploit $S/app
printf "FLAG{kasan_run}\n" > $S/flag; chmod 400 $S/flag
cp /work/userspace/init $S/init; chmod +x $S/init $S/launch $S/app
(cd $S && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initrd-kasan-exp.cpio.gz'
boot_main "$OUT/initrd-kasan-exp.cpio.gz"
echo "=== EXPLOIT under KASAN ==="; grep -aE 'GATE=|KASAN|BUG|use-after-free|Oops|stack-out|slab-out' $OUT/kmain.log | head || true
E_OK=0; if grep -q "GATE=root" $OUT/kmain.log; then E_OK=1; fi
grep -qiE 'KASAN|use-after-free|slab-out-of-bounds' $OUT/kmain.log && echo "KASAN SPLAT SEEN (unexpected ones = bug)" || echo "no KASAN splat"
echo "HONEST_CLEAN=$H_OK  EXPLOIT_ROOT=$E_OK"
