#!/bin/bash
set -euo pipefail
ROOT=/work; OUT="$ROOT/build/out"
MAIN="$OUT/linux-thejh"; SRC="$OUT/linux-thejh-kasan"; JOBS="$(nproc)"
git config --global --add safe.directory "$MAIN"
git config --global --add safe.directory "$SRC"
[ -d "$SRC" ] || git -C "$MAIN" worktree add -f --detach "$SRC" HEAD
cd "$SRC"
if [ ! -f .config ]; then
	cp "$ROOT/build/kconfig" .config
	./scripts/config --enable KASAN --enable KASAN_GENERIC --enable KASAN_INLINE --enable STACKTRACE
	make olddefconfig >/dev/null
fi
make -j"$JOBS" KCFLAGS="-Wno-error" bzImage >/dev/null
cp vmlinux.symvers Module.symvers
make -j"$JOBS" KCFLAGS="-Wno-error" modules_prepare >/dev/null
test -f scripts/module.lds
rm -f /work/kernel/npu/npu.ko /work/kernel/npu/*.o /work/kernel/npu/.*.cmd
make -C "$SRC" M=/work/kernel/npu modules >/dev/null
test -f /work/kernel/npu/npu.ko
cp arch/x86/boot/bzImage "$OUT/bzImage.kasan"
cp /work/kernel/npu/npu.ko "$OUT/npu.ko.kasan"
rm -f /work/kernel/npu/npu.ko /work/kernel/npu/*.o /work/kernel/npu/.*.cmd
echo "[kasan] DONE"
