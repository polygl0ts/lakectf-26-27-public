#!/bin/bash
# Build the deploy image from the challenge root (pwn-sandwich/), which holds the
# single canonical Dockerfile + run.sh. The freshly built kernel /
# firmware / initramfs are synced up from build/out first.
set -euo pipefail
cd "$(dirname "$0")/.."        # source/
ROOT=..                        # pwn-sandwich/

for f in bzImage firmware.elf base-initramfs.cpio; do
	cp "build/out/$f" "$ROOT/$f"
done
docker build -q -t sandwich-deploy "$ROOT" >/dev/null
echo "built sandwich-deploy (from challenge root)"
