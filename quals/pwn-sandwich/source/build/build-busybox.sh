#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=sandwich-kbuild; OUT=build/out; BBVER=1.36.1

docker run --rm -v "$PWD":/work -w /work $IMG bash -c '
set -e
cd build/out
if [ ! -d "busybox-'$BBVER'" ]; then
	[ -f "busybox-'$BBVER'.tar.bz2" ] || wget -q "https://busybox.net/downloads/busybox-'$BBVER'.tar.bz2"
	tar xf "busybox-'$BBVER'.tar.bz2"
fi
cd "busybox-'$BBVER'"
make defconfig >/dev/null
sed -i "s/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/" .config
sed -i "s/^CONFIG_FEATURE_EDITING=y/# CONFIG_FEATURE_EDITING is not set/" .config
sed -i "s/^CONFIG_FEATURE_EDITING_ASK_TERMINAL=y/# CONFIG_FEATURE_EDITING_ASK_TERMINAL is not set/" .config
sed -i "s/^CONFIG_TC=y/# CONFIG_TC is not set/" .config
sed -i "s/^CONFIG_MODPROBE_SMALL=y/# CONFIG_MODPROBE_SMALL is not set/" .config
yes "" | make oldconfig >/dev/null
make -j"$(nproc)" >/dev/null
cp busybox /work/build/out/busybox
'
echo "[busybox] -> $OUT/busybox"
docker run --rm -v "$PWD":/work -w /work $IMG sh -c 'file build/out/busybox | cut -d, -f1-3'
