REPOSITORY_URL=https://github.com/thejh/linux
COMMIT_HASH=699594e8888db3d7fa9bbaec1323371416e6489e

```bash
HERE=$PWD

cd ~/opt/linux-thejh
git checkout 699594e8888db3d7fa9bbaec1323371416e6489e

make mrproper
wget https://storage.googleapis.com/kernelctf-build/releases/hardened-v1-7.2-rc5/.config -O .config

./scripts/config --enable CONFIG_DEBUG_INFO
./scripts/config --enable CONFIG_DEBUG_INFO_DWARF5
./scripts/config --enable CONFIG_GDB_SCRIPTS
./scripts/config --enable CONFIG_DEBUG_KERNEL
./scripts/config --enable CONFIG_FRAME_POINTER

# make compilation go faster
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

./scripts/config --disable CONFIG_KMALLOC_PARTITION_CACHES

make olddefconfig

cp .config $HERE/kconfig

make -j $(nproc) HOSTCC=gcc-14 CC=gcc-14 KCFLAGS="-Wno-error"
make -j $(nproc) HOSTCC=gcc-14 CC=gcc-14 modules_prepare
./scripts/clang-tools/gen_compile_commands.py

cd $HERE

cp ~/opt/linux-thejh/arch/x86/boot/bzImage .
cp ~/opt/linux-thejh/vmlinux .

make -C ~/opt/linux-thejh M=$HERE/source modules
```
