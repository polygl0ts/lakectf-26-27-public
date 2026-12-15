#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=sandwich-kbuild

[ -f build/out/bzImage ] || { echo "build/out/bzImage missing - run build/build-kernel.sh first"; exit 1; }

echo "[package] firmware (bare-metal aarch64)"
bash build/build-firmware.sh

echo "[package] kernel module"
docker run --rm -v "$PWD":/work -w /work $IMG bash build/build-module.sh >/dev/null

echo "[package] seccomp launcher"
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall userspace/launch.c -o build/out/launch

echo "[package] example client (also a compile-check of the shipped source)"
docker run --rm -v "$PWD":/work -w /work $IMG \
	gcc -static -O2 -Wall -Wextra -I common common/npu_client.c -o build/out/npu_client

echo "[package] busybox (static, no line editing)"
[ -f build/out/busybox ] || bash build/build-busybox.sh

echo "[package] base initramfs (busybox + npu.ko + launch + init)"
docker run --rm -v "$PWD":/work -w /work $IMG bash build/mk-base-initramfs.sh >/dev/null

echo "[package] deploy image (syncs bzImage/firmware/initramfs up to the root)"
bash build/build-deploy.sh

echo "[package] handout tarball"
( cd .. && ./pack-handout.sh )

echo "[package] DONE  handout=../sandwich_handout.tar.gz  image=sandwich-deploy"
echo "          validate with: bash build/selftest.sh"
