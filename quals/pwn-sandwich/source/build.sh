#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
KBUILD=sandwich-kbuild

if ! docker image inspect "$KBUILD" >/dev/null 2>&1; then
	echo "[build] building $KBUILD image"
	docker build -t "$KBUILD" - < build/Dockerfile.kbuild
fi

if [ ! -f build/out/bzImage ]; then
	echo "[build] building x86-64 kernel (first run only)"
	docker run --rm -v "$PWD":/work -w /work "$KBUILD" bash build/build-kernel.sh
fi

echo "[build] packaging"
bash build/package.sh

echo
echo "[build] DONE"
echo "  handout: sandwich_handout.tar.gz"
echo "  server : docker run --device /dev/kvm -p 1337:1337 sandwich-deploy"
