REPOSITORY_URL=https://github.com/thejh/linux
COMMIT_HASH=699594e8888db3d7fa9bbaec1323371416e6489e

No n-day for hardened instance? Ah, such a shame..

```bash
HERE=$PWD

cd ~/opt/linux-thejh
git checkout 699594e8888db3d7fa9bbaec1323371416e6489e

make mrproper
wget https://storage.googleapis.com/kernelctf-build/releases/hardened-v1-7.2-rc5/.config -O .config

./scripts/config --enable CONFIG_DEBUG_INFO_DWARF5
./scripts/config --enable CONFIG_GDB_SCRIPTS
./scripts/config --enable CONFIG_DEBUG_KERNEL

make LLVM=1 olddefconfig

cp .config $HERE/kconfig

make LLVM=1 -j $(nproc)
./scripts/clang-tools/gen_compile_commands.py

cd $HERE

cp ~/opt/linux-thejh/arch/x86/boot/bzImage .
cp ~/opt/linux-thejh/vmlinux .
```

We use LLVM=1 because that's how kernelctf builds it: 
https://github.com/google/security-research/blob/dd9c753bdb2ae51e8214e50be313283daa400713/kernelctf/build_release.sh#L76

I used:
```bash
$ clang --version
clang version 23.1.5
```
