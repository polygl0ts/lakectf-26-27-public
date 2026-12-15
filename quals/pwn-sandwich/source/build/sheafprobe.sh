#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/out; IMG=sandwich-kbuild
ARGS="${*:-burst 2000 12}"

docker run --rm -v "$PWD":/work -w /work/build/sheafprobe $IMG make >/dev/null 2>&1
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -Wextra -I common build/sheaftest.c -o $OUT/sheaftest
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall userspace/launch.c -o $OUT/launch
docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
STAGE=$(mktemp -d); chmod 0755 $STAGE
mkdir -p $STAGE/proc $STAGE/sys $STAGE/dev $STAGE/tmp $STAGE/bin; chmod 1777 $STAGE/tmp
cp /usr/bin/busybox $STAGE/bin/
for a in sh mount insmod poweroff cat ls grep dmesg echo awk head sleep; do ln -sf busybox $STAGE/bin/$a; done
cp /work/build/sheafprobe/sheafprobe.ko $STAGE/
cp /work/build/out/launch    $STAGE/launch
cp /work/build/out/sheaftest $STAGE/sheaftest
sed "s|/sheaftest ARGS|/sheaftest '"$ARGS"'|" /work/build/init-sheaf > $STAGE/init
chmod +x $STAGE/init $STAGE/launch $STAGE/sheaftest
(cd $STAGE && find . -print0 | cpio --null -o -H newc 2>/dev/null) | gzip -9 > /work/build/out/initramfs-sheaf'"${SHEAFTAG:-}"'.cpio.gz'

LOG="${SHEAFLOG:-$OUT/sheaf.log}"
IRD="$OUT/initramfs-sheaf${SHEAFTAG:-}.cpio.gz"
rm -f "$LOG"
timeout 900 qemu-system-x86_64 -accel tcg -cpu qemu64,+smep,+smap -no-reboot -M q35 -smp 1 -m 512 -nographic \
	-kernel $OUT/bzImage -initrd "$IRD" \
	-append "console=ttyS0 panic=-1" > "$LOG" 2>&1 || true
grep -aE "SHEAFTEST|SUMMARY|first landing|SYM |WORDS|poke:|check:" "$LOG" || tail -30 "$LOG"
