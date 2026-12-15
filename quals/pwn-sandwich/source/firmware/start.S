/*
 * start.S - bare-metal aarch64 entry for the Sandwich coprocessor firmware.
 *
 * QEMU '-M virt -kernel firmware.elf' enters here at the reset address with the
 * MMU off. We drop to EL1 if we came in at EL2, set up a stack, zero BSS, and
 * hand control to cmain(), which brings up the MMU and the mailbox. There is no
 * operating system: this image *is* the coprocessor.
 */
	.section .text._start, "ax"
	.global _start
_start:
	/* If we entered at EL2, configure a 64-bit EL1 and eret down to it. */
	mrs	x0, CurrentEL
	lsr	x0, x0, #2
	cmp	x0, #2
	b.ne	1f
	mov	x0, #(1 << 31)		/* HCR_EL2.RW = 1 (EL1 is AArch64) */
	msr	hcr_el2, x0
	mov	x0, #0x3c5		/* EL1h, DAIF masked */
	msr	spsr_el2, x0
	adr	x0, 1f
	msr	elr_el2, x0
	eret
1:
	/* Mask interrupts; we poll. */
	msr	daifset, #0xf

	/* Stack. */
	ldr	x0, =_stack_top
	mov	sp, x0

	/* Zero BSS (8 bytes at a time; linker aligns both ends to 8). */
	ldr	x1, =_bss_start
	ldr	x2, =_bss_end
2:	cmp	x1, x2
	b.hs	3f
	str	xzr, [x1], #8
	b	2b
3:
	bl	cmain
4:	wfi				/* cmain never returns */
	b	4b
