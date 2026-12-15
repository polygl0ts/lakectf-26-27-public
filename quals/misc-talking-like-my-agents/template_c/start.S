# Entry point: PC 0x00400000. Set up a stack below the output region, run main(), halt.
.section .text.start
.globl _start
_start:
    li   sp, 0x10010f00   # stack grows down from the output region
    call main
    li   a7, 1            # ECALL 1 = halt
    ecall
