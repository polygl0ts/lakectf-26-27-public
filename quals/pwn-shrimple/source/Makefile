obj-m += shrimpler.o
EXTRA_CFLAGS += -g
KERNEL_DIR="$(HOME)/opt/linux/"
CFLAGS_shrimpler.o += -fno-stack-protector

module: shrimpler.c
	make LLVM=1 -C $(KERNEL_DIR) M=$(PWD) modules
	$(KERNEL_DIR)/scripts/clang-tools/gen_compile_commands.py -d $(PWD)
	cp shrimpler.ko rootfs/shrimpler.ko

clean_module:
	make -C $(KERNEL_DIR) M=$(PWD) clean

.PHONE: clean_module
