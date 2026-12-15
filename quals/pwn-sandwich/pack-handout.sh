#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

H=handout
ARCHIVE=sandwich_handout.tar.gz
BUILT=source/build/out
FAKE='EPFL{test}'

for f in bzImage firmware.elf base-initramfs.cpio; do
	[ -f "$f" ] || { echo "pack-handout: missing ./$f (run build/package.sh)" >&2; exit 1; }
done

rm -rf "$H"
mkdir -p "$H/source/userspace" "$H/source/kernel/npu"

cp bzImage firmware.elf "$H"/

d="$(mktemp -d)"; printf '%s\n' "$FAKE" > "$d/flag"
( cat base-initramfs.cpio; cd "$d" && echo flag | cpio -o -H newc 2>/dev/null ) > "$H/rootfs.cpio"
rm -rf "$d"
printf '%s\n' "$FAKE" > "$H/flag"

if [ -d "$BUILT" ]; then
	cp "$BUILT"/npu.ko "$H"/npu.ko
	objcopy --strip-debug "$BUILT"/linux-thejh/vmlinux "$H"/vmlinux
	cp source/build/kconfig "$H"/kconfig
else
	echo "pack-handout: warning: $BUILT absent - handout will lack npu.ko/vmlinux/kconfig" >&2
fi

cp source/userspace/launch.c source/common/npu_client.c              "$H/source/userspace/"
cp source/kernel/npu/npu.c source/kernel/npu/npu_mbox.h source/common/mbox.h "$H/source/kernel/npu/"
cp source/common/npu_uapi.h source/common/nim.h                      "$H/source/"

cp run run.sh Dockerfile "$H"/
cp -r qemu-vendor "$H"/
cp source/dist/BUILDING.md "$H"/BUILDING.md
cp source/dist/upload.sh   "$H"/upload.sh
chmod +x "$H"/run "$H"/run.sh "$H"/upload.sh

rm -f "$ARCHIVE"
tar czf "$ARCHIVE" -C "$H" .

REAL="$(grep -oE 'EPFL\{[^"}]*\}' challenge.yaml | grep -vF "$FAKE" | head -1 || true)"
if [ -n "$REAL" ] && tar xzOf "$ARCHIVE" 2>/dev/null | grep -aqF "$REAL"; then
	echo "pack-handout: REFUSING - real flag ($REAL) present in handout" >&2
	rm -f "$ARCHIVE"; exit 1
fi

echo "pack-handout: wrote $ARCHIVE ($(du -h "$ARCHIVE" | cut -f1)); handout flag = $FAKE"
