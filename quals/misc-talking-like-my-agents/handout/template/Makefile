CROSS_COMPILE ?= riscv64-unknown-elf-
SOURCE ?= solution.asm
OUTPUT ?= solution.bin
ENTRY ?= _start
OBJECT = $(basename $(OUTPUT)).o
ELF = $(basename $(OUTPUT)).elf
AS = $(CROSS_COMPILE)as
LD = $(CROSS_COMPILE)ld
OBJCOPY = $(CROSS_COMPILE)objcopy
OBJDUMP = $(CROSS_COMPILE)objdump

.PHONY: all disasm clean
all: $(OUTPUT)

$(OBJECT): $(SOURCE)
	$(AS) -march=rv32i_zicntr -mabi=ilp32 -mno-relax $< -o $@

$(ELF): $(OBJECT)
	$(LD) -m elf32lriscv --no-relax -Ttext=0x400000 -e $(ENTRY) $< -o $@

$(OUTPUT): $(ELF)
	$(OBJCOPY) -O binary -j .text $< $@

disasm: $(ELF)
	$(OBJDUMP) -d $<

clean:
	rm -f $(OBJECT) $(ELF) $(OUTPUT)
