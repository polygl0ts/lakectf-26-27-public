#!/bin/bash
set -euo pipefail
SRC="$1"; HDR="$2"; NAME="$3"
TMP="$(mktemp -d)"
aarch64-linux-gnu-gcc -ffreestanding -nostdlib -fno-stack-protector -fno-pic \
	-fno-jump-tables -Os -Wall -I common -I solve -c "$SRC" -o "$TMP/p.o"

if aarch64-linux-gnu-nm "$TMP/p.o" | grep -qE ' U '; then
	echo "payload has undefined symbols (libc call emitted):" >&2
	aarch64-linux-gnu-nm "$TMP/p.o" | grep -E ' U ' >&2
	exit 1
fi
if ! aarch64-linux-gnu-nm "$TMP/p.o" | grep -qE '^0+ T _start$'; then
	echo "payload _start is not at offset 0:" >&2
	aarch64-linux-gnu-nm "$TMP/p.o" | grep ' T ' >&2
	exit 1
fi

aarch64-linux-gnu-objcopy -O binary -j .text "$TMP/p.o" "$TMP/p.bin"
{
	echo "/* generated from $SRC - do not edit */"
	echo "static const unsigned char ${NAME}[] = {"
	od -An -v -tu1 "$TMP/p.bin" | awk '{for(i=1;i<=NF;i++)printf "0x%02x,",$i; print ""}'
	echo "};"
} > "$HDR"
echo "payload: $(wc -c < "$TMP/p.bin") bytes -> $HDR"
rm -rf "$TMP"
