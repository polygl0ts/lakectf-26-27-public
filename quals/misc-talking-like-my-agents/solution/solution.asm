.section .text
.globl _start
_start:

# Handwritten :), maybe at most tweak the cycle count such that the cache lookups line up

li s1, 0x10010070  # Cache Line
li s2, 0x10010f00   # Memory Address
li s3, 1024+68 # cycle count
li s4, 0 # Bit counter
li s5, 8
li s6, 512 # Number of bits Total

# li t3, 0xFFFFFFFF

# ###################################################
# Wait
start_wait:
    rdcycle t0 # Read the current cycle
    blt t0, s3, start_wait

# Timing the Cache
rdcycle t2
lw s0, (s1) 
rdcycle t1
addi t1, t1, -10 # Cache Lookup takes > 10 cycle
slt t2, t2, t1 # Getting the current bit

# Pushing to MSB
slli t3, t3, 1
or  t3, t3, t2

addi s4, s4, 1
bne  s4, s5, next

# Store in Memory
sb t3, (s2)
addi s2, s2, 1
li s4, 0


next:
    # Go to the next bit
    addi s3, s3, 128  # 128 cycles per bit sent 

    # Loop Logic
    addi s6, s6, -1
    bge  s6, zero, start_wait

li a7, 1
ecall



