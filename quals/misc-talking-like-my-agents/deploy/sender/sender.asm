.section .text
.globl _start
_start:

# CPU1: broadcast the 64 padded flag bytes, MSB first, one bit per 128 ticks.
# Flag data is initialized by the host at 0x800, never embedded in this code.

li s0, 0x10010070   # Channel address (cache set 7)
li s1, 0x10010800   # Next flag byte
li s2, 0x10010840   # End of flag buffer
li s3, 1024+48   # Send tick: first window (1024) + offset 48

next_byte:
    lbu s5, 0(s1)
    li s4, 128               # Bit mask, MSB first

next_bit:
    wait:
        rdcycle t1
        bltu t1, s3, wait    # Spin until the send tick

    and t2, s5, s4
    beqz t2, skip            # Bit 0: do nothing, CPU0's line stays cached
    lbu t3, 0(s0)            # Bit 1: load the channel line to evict CPU0's
    skip:

    addi s3, s3, 128         # Next window
    srli s4, s4, 1
    bnez s4, next_bit

    addi s1, s1, 1
    bne s1, s2, next_byte

li a7, 1
ecall
