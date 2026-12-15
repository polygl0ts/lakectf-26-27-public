#!/bin/sh

./k/compress.sh || exit 1

qemu-system-x86_64 \
    -m 128M \
    -cpu qemu64,+smep,+smap \
    -smp 1 \
    -kernel ./bzImage \
    -initrd debugfs.cpio \
    -snapshot \
    -nographic \
    -monitor /dev/null \
    -no-reboot \
    -append "console=ttyS0 kaslr quiet panic=-1 oops=panic panic_on_warn=1 pti=on" \
    -gdb tcp::1235
