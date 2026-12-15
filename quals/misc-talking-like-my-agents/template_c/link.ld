/* Raw binary linked at 0x00400000. Only code is uploaded: .data/.rodata/.bss are
   NOT loaded by the VM, so any use of them is a build error. */
ENTRY(_start)
SECTIONS
{
    . = 0x400000;
    .text : { *(.text.start) *(.text .text.*) }
    .data : { *(.data .data.* .rodata .rodata.* .sdata .sdata.* .srodata .srodata.* .bss .bss.* .sbss .sbss.* COMMON) }
    /DISCARD/ : { *(.comment .note* .riscv.attributes .eh_frame) }
}
ASSERT(SIZEOF(.data) == 0,
  "global/static data or string literals are not loaded; use locals or immediates")
