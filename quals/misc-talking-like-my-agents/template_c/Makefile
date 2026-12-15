CROSS_COMPILE ?= riscv64-unknown-elf-
SOURCES ?= main.c
OUTPUT ?= solution.bin
CC = $(CROSS_COMPILE)gcc
OBJCOPY = $(CROSS_COMPILE)objcopy
OBJDUMP = $(CROSS_COMPILE)objdump

# RV32I + Zicntr only: no multiply/divide, no compressed, no linker relaxation.
CFLAGS ?= -Os
ALLFLAGS = -march=rv32i_zicntr -mabi=ilp32 -mno-relax -mstrict-align \
           -ffreestanding -fno-pic -fno-jump-tables -fno-builtin \
           -fno-stack-protector -fno-asynchronous-unwind-tables \
           -Wall -Wextra -Wno-array-bounds $(CFLAGS)
LDFLAGS = -nostdlib -nostartfiles -static -Wl,-T,link.ld -Wl,--no-relax

ELF = $(basename $(OUTPUT)).elf

.PHONY: all asm disasm size clean
all: $(OUTPUT) size

$(ELF): start.S $(SOURCES) link.ld
	$(CC) $(ALLFLAGS) $(LDFLAGS) start.S $(SOURCES) -lgcc -o $@

$(OUTPUT): $(ELF)
	$(OBJCOPY) -O binary -j .text $< $@

# Show the assembly the compiler generates for your C (written to main.s).
asm: $(SOURCES)
	$(CC) $(ALLFLAGS) -S $(SOURCES) -o main.s
	@cat main.s

# Disassemble the linked program that will actually run.
disasm: $(ELF)
	$(OBJDUMP) -d $<

size: $(OUTPUT)
	@echo "$(OUTPUT): $$(wc -c < $(OUTPUT)) bytes ($$(( $$(wc -c < $(OUTPUT)) / 4 )) instructions, limit 4096)"

clean:
	$(RM) $(ELF) $(OUTPUT) main.s
