# CPU0 starter in C

Write `main.c`, run `make`, upload `solution.bin`. Needs `riscv64-unknown-elf-gcc`
(Debian/Ubuntu/WSL: `sudo apt-get install gcc-riscv64-unknown-elf make`).

```sh
make -C template_c            # build solution.bin and print its size
make -C template_c asm        # show the assembly GCC generates for main.c
make -C template_c disasm     # disassemble the linked program that will run
make -C template_c clean
```

`make SOURCES="main.c other.c"` builds several files; `make CFLAGS=-O0` disables
optimization (watch the 4096-instruction limit).

## Rules of the machine

- Target is RV32I + Zicntr: no multiply/divide, no floating point, no compressed
  code. `a * b` on non-constants pulls in `__mulsi3` from libgcc, which is slow;
  prefer shifts.
- Only `.text` is uploaded. Global/static variables and string literals would live
  in `.data`/`.rodata`/`.bss`, which the VM never loads, so the linker script makes
  that a build error. Use locals and constants.
- `start.S` sets `sp = 0x10010F00` (stack grows down through `0x10010000`–`0x10010EFF`), calls
  `main`, then halts with `ecall` 1 when it returns.
- Output is 16 words at `0x10010F00`–`0x10010F3F`. Access it, and the channel address `0x10010070`,
  through `volatile` pointers so the compiler can't drop or reorder the loads.
- Use `rdcycle()` (inline `rdcycle` instruction) for timing; see `main.c`.
