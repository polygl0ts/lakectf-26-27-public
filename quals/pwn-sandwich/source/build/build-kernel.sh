#!/bin/bash
set -euo pipefail

REPO=https://github.com/thejh/linux
COMMIT=699594e8888db3d7fa9bbaec1323371416e6489e
CONFIG=https://storage.googleapis.com/kernelctf-build/releases/hardened-v1-7.2-rc5/.config

ROOT=/work
OUT="$ROOT/build/out"
SRC="$OUT/linux-thejh"
JOBS="$(nproc)"

mkdir -p "$OUT"
git config --global --add safe.directory "$SRC"

if [ ! -d "$SRC/.git" ]; then
	git init -q "$SRC"
	git -C "$SRC" remote add origin "$REPO"
fi
if [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
	echo "[kbuild] fetching $COMMIT"
	git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
	git -C "$SRC" checkout -q "$COMMIT"
fi

cd "$SRC"

if [ ! -f .config ]; then
	echo "[kbuild] configuring (kernelCTF hardened-v1-7.2-rc5)"
	wget -q "$CONFIG" -O .config

	./scripts/config --enable CONFIG_DEBUG_INFO
	./scripts/config --enable CONFIG_DEBUG_INFO_DWARF5
	./scripts/config --enable CONFIG_GDB_SCRIPTS
	./scripts/config --enable CONFIG_DEBUG_KERNEL
	./scripts/config --enable CONFIG_FRAME_POINTER

	./scripts/config --disable CONFIG_ETHERNET
	./scripts/config --disable CONFIG_NETWORK_FILESYSTEMS
	./scripts/config --disable CONFIG_BTRFS_FS
	./scripts/config --disable CONFIG_XFS_FS
	./scripts/config --disable CONFIG_MD
	./scripts/config --disable CONFIG_INFINIBAND
	./scripts/config --disable CONFIG_ATA
	./scripts/config --disable CONFIG_SCSI
	./scripts/config --disable CONFIG_DRM
	./scripts/config --disable CONFIG_TARGET_CORE
	./scripts/config --disable CONFIG_FUNCTION_TRACER

	# Challenge tuning: drop per-call-site random kmalloc partitioning so the
	# intended keyctl donor can reclaim the (variable-size) request block. The
	# fixed/varsize split (CONFIG_KMALLOC_SPLIT_VARSIZE) and SLAB_BUCKETS stay.
	./scripts/config --disable CONFIG_KMALLOC_PARTITION_CACHES

	make olddefconfig
	cp .config "$ROOT/build/kconfig"
fi

echo "[kbuild] building bzImage (-j$JOBS)"
make -j"$JOBS" HOSTCC=gcc-14 CC=gcc-14 KCFLAGS="-Wno-error" bzImage
make -j"$JOBS" HOSTCC=gcc-14 CC=gcc-14 KCFLAGS="-Wno-error" modules_prepare
cp vmlinux.symvers Module.symvers

cp arch/x86/boot/bzImage "$OUT/bzImage"
echo "[kbuild] DONE -> $OUT/bzImage"
