"""Assembly sources used by the tests, so they don't depend on files outside tests/."""

# Writes 0x12345678 and then 0x00434241 to the first two output words.
OUTPUT_EXAMPLE = '''
li t0, 0x10010f00
li t1, 0x12345678
sw t1, 0(t0)
li t1, 0x434241
sw t1, 4(t0)
li a7, 1
ecall
'''

# Reference receiver: recovers the 64 broadcast flag bytes through the cache
# channel and stores them at the output region.
RECEIVER = '''
li s1, 0x10010070    # channel line (cache set 7)
li s2, 0x10010f00    # output pointer
li s3, 1024          # start tick of the current window
li s4, 64            # bytes left

next_byte:
    li t3, 0
    li s6, 8

next_bit:
    wait_prime:
        rdcycle t0
        bltu t0, s3, wait_prime
    lbu t1, 0(s1)            # prime

    addi t2, s3, 80
    wait_probe:
        rdcycle t0
        bltu t0, t2, wait_probe

    rdcycle t0
    lbu t1, 0(s1)            # probe
    rdcycle t1
    sub t1, t1, t0
    sltiu t1, t1, 5          # 1 if hit
    xori t1, t1, 1           # 1 if miss (sender sent a 1)

    slli t3, t3, 1
    or t3, t3, t1

    addi s3, s3, 128
    addi s6, s6, -1
    bnez s6, next_bit

sb t3, 0(s2)
addi s2, s2, 1
addi s4, s4, -1
bnez s4, next_byte

li a7, 1
ecall
'''
