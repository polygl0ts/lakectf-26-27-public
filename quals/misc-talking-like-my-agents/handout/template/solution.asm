.section .text
.globl _start
_start:

li t0, 0x10010f00 # Address
li t1, 0x12345678 # Value
sw t1, 0(t0)

rdcycle t1
sh t1, 4(t0)

li t1, 0x43
sb t1, 6(t0)

li a7, 1
ecall
