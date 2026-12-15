/*
 * fw.ld - link the coprocessor firmware as a flat bare-metal image.
 *
 * The QEMU 'virt' machine places RAM at 0x40000000 and enters '-kernel' images
 * there. Everything is one contiguous blob: entry stub, code, data, BSS (which
 * holds the MMU page table), then a stack.
 */
ENTRY(_start)

SECTIONS
{
	. = 0x40000000;

	.text : {
		KEEP(*(.text._start))
		*(.text*)
	}
	.rodata : { *(.rodata*) }
	.data   : { *(.data*) }

	. = ALIGN(8);
	_bss_start = .;
	.bss (NOLOAD) : { *(.bss*) *(COMMON) }
	. = ALIGN(8);
	_bss_end = .;

	. = ALIGN(16);
	. = . + 0x10000;	/* 64 KiB stack */
	_stack_top = .;

	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
