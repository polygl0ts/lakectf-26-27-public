#!/bin/sh
SHM=/tmp/ivshmem

/usr/bin/qemu-system-aarch64 \
    -M virt -cpu cortex-a57 -smp 1 -m 256 -nographic \
    -kernel ./firmware.elf \
    -object memory-backend-file,id=ivshmem,share=on,mem-path="$SHM",size=16M \
    -device ivshmem-plain,memdev=ivshmem >/dev/null 2>&1 &

exec /usr/bin/qemu-system-x86_64 \
    -accel tcg -cpu qemu64,+smep,+smap -no-reboot -M q35 -smp 1 -m 512 \
    -display none -serial stdio -monitor none \
    -kernel ./bzImage -initrd ./rootfs.cpio \
    -append "console=ttyS0 panic=-1 quiet" \
    -object memory-backend-file,id=ivshmem,share=on,mem-path="$SHM",size=16M \
    -device ivshmem-plain,memdev=ivshmem
