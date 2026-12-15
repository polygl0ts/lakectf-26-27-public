#!/bin/bash
set -euo pipefail
OUT=/work/build/out
STAGE="$(mktemp -d)"; chmod 0755 "$STAGE"
mkdir -p "$STAGE"/proc "$STAGE"/sys "$STAGE"/dev "$STAGE"/tmp "$STAGE"/bin
chmod 1777 "$STAGE/tmp"
cp "$OUT/busybox" "$STAGE/bin/busybox"
for a in sh mount insmod poweroff cat ls grep echo chmod chown mkdir cp \
         base64 gzip gunzip rm id sleep head tail od printf env wc dd stty; do
	ln -sf busybox "$STAGE/bin/$a"
done
cp "$OUT/npu.ko"   "$STAGE/npu.ko"
cp "$OUT/launch"   "$STAGE/launch";  chmod 0755 "$STAGE/launch"
cp "$OUT/npu_client" "$STAGE/npu_client"; chmod 0755 "$STAGE/npu_client"
ln -sf /npu_client "$STAGE/bin/npu_client"
cp /work/userspace/init "$STAGE/init"; chmod 0755 "$STAGE/init"
( cd "$STAGE" && find . -print0 | cpio --null -o -H newc 2>/dev/null ) > "$OUT/base-initramfs.cpio"
rm -rf "$STAGE"
echo "base initramfs -> build/out/base-initramfs.cpio"
