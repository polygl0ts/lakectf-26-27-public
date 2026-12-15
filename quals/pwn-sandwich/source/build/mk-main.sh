#!/bin/bash
set -euo pipefail
APP="$1"; INIT="$2"; OUT="$3"
STAGE="$(mktemp -d)"; chmod 0755 "$STAGE"
mkdir -p "$STAGE"/proc "$STAGE"/sys "$STAGE"/dev "$STAGE"/bin
cp /usr/bin/busybox "$STAGE/bin/"
for a in sh mount insmod rmmod poweroff cat ls sleep dmesg echo mkdir chmod nc id grep; do
	ln -sf busybox "$STAGE/bin/$a"
done
cp /work/build/out/npu.ko "$STAGE/npu.ko"
cp "$APP" "$STAGE/app";  chmod 0755 "$STAGE/app"
cp "$INIT" "$STAGE/init"; chmod 0755 "$STAGE/init"
( cd "$STAGE" && find . -print0 | cpio --null -o -H newc 2>/dev/null ) | gzip -9 > "$OUT"
rm -rf "$STAGE"
echo "main initramfs -> $OUT"
