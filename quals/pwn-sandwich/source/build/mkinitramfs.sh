#!/bin/bash
set -euo pipefail
INIT="$1"; OUT="$2"; shift 2
STAGE="$(mktemp -d)"; chmod 0755 "$STAGE"
mkdir -p "$STAGE"/proc "$STAGE"/sys "$STAGE"/dev
cp "$INIT" "$STAGE/init"; chmod 0755 "$STAGE/init"
for pair in "$@"; do
	src="${pair%%:*}"; dst="${pair#*:}"
	mkdir -p "$STAGE/$(dirname "$dst")"
	cp "$src" "$STAGE/$dst"
done
( cd "$STAGE" && find . -print0 | cpio --null -o -H newc 2>/dev/null ) | gzip -9 > "$OUT"
rm -rf "$STAGE"
echo "initramfs -> $OUT"
