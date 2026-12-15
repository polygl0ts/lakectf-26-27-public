#!/bin/bash
set -euo pipefail
KDIR=/work/build/out/linux-thejh
[ -f "$KDIR/Module.symvers" ] || cp "$KDIR/vmlinux.symvers" "$KDIR/Module.symvers"
make -C "$KDIR" M=/work/kernel/npu modules
cp /work/kernel/npu/npu.ko /work/build/out/npu.ko
echo "[module] DONE -> build/out/npu.ko"
