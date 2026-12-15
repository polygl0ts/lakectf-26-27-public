# Monkey CPU: RV32I machine reference

## Two cores and one clock

CPU0 executes your uploaded program. CPU1 executes `deploy/sender/sender.bin`. Both
start at PC `0x00400000` with zeroed registers and share one simulated clock, starting
at tick 0. Every tick has an issue phase followed by a commit phase: both ready
cores may issue one instruction using the state at the start of the tick, then
completed instructions commit at the end. Python's evaluation order has no
architectural significance.

Each core has 32 unsigned 32-bit registers, a separate instruction memory and
4096 bytes of **private data RAM**. `x0` always reads zero. Standard RISC-V ABI
register names are accepted. Both cores may use the same numerical data address,
but a load or store can access only the issuing core's RAM. Cache interference
changes latency without transferring memory contents.

Arithmetic, branches and counter reads take one tick. Loads/stores take one tick
on a cache hit or ten on a miss, including the issuing tick. A stalled core
cannot issue another instruction; the other core and shared clock keep advancing.
Memory writes, register results and PC changes become visible on completion.

`rdcycle rd` reads the low 32 bits of the shared clock at the start of its tick;
`rdcycleh rd` reads the upper 32 bits. These encode CSRRS reads of `0xC00` and
`0xC80` with rs1=x0. There are no other CSR operations. RDCYCLE/load/RDCYCLE
therefore measures **2 ticks for a hit** or **11 ticks for a miss**.

## Instructions and binary format

Upload 1–4096 little-endian, 32-bit instruction words (4–16384 bytes), without an
ELF header. The PC advances by four bytes. Direct branches/JAL use signed byte
displacements from their own PC; targets are checked before execution. JAL/JALR
save PC+4; JALR clears target bit zero. All executed PCs must be four-byte aligned
and inside the submitted code. Falling off the end faults. Code is immutable,
separate from data RAM, and instruction fetches do not use the data cache.

Supported RV32I instructions:

| Group | Instructions |
| --- | --- |
| Register arithmetic | `add sub sll slt sltu xor srl sra or and` |
| Immediate arithmetic | `addi slti sltiu xori ori andi slli srli srai` |
| Upper immediates | `lui auipc` |
| Loads / stores | `lb lh lw lbu lhu` / `sb sh sw` |
| Branches | `beq bne blt bge bltu bgeu` |
| Jumps | `jal jalr` |
| System / ordering | `ecall ebreak fence` |
| Counter reads | `rdcycle rdcycleh` |

Register arithmetic takes `rd, rs1, rs2`; immediate arithmetic takes
`rd, rs1, imm`. Arithmetic and addressing immediates are signed 12-bit numbers.
Immediate shifts take 0–31; register shifts use the low five bits. LUI/AUIPC take
an unsigned 20-bit field. Arithmetic wraps modulo 2^32; signed operations use
two's complement.

Memory syntax is `lbu rd, offset(rs1)` or `sw rs2, offset(rs1)`. Data is
little-endian, with natural alignment required for halfwords and words. Invalid
or out-of-range accesses fault, including loads into x0. FENCE accepts masks
such as `fence rw, rw`; it costs one tick and is a no-op in this blocking model.
EBREAK faults. Multiplication, floating point, compressed and atomic extensions
are unsupported.

Assemble with GNU RISC-V binutils using `-march=rv32i_zicntr -mabi=ilp32`.
Disable linker relaxation and link `.text` at `0x00400000`. See `template/README.md`
for commands. Standard GNU pseudoinstructions (`li`, `mv`, `nop`, `j`, `ret`,
`beqz`, `bnez`) expand to real instructions. Use `#` comments. There is no `halt`
pseudoinstruction: use `li a7, 1` and `ecall`. Uploaded code contains only `.text`;
ELF data sections do not initialize private RAM. Initialize RAM using stores.

ECALL **1** in a7/x17 halts that core. All other environment calls fault.
There are no file, network, console, cross-core-memory, or flag syscalls.
CPU0 halting ends a run; CPU1 halting allows CPU0 to continue. The host stops at
100,000 ticks or a two-second wall-clock deadline and returns CPU0 output.

## Memory map

There is no shared address space, no memory-mapped I/O and no virtual memory.
Each core has two independent memories, and an address means something only to the
core that issues it.

The layout follows the RARS default configuration where it can:

| Segment | RARS default | This machine |
| --- | --- | --- |
| Text (code) | `0x00400000` | `0x00400000`, initial PC, read-only |
| Static data | `0x10010000` | `0x10010000`–`0x10010FFF` (4 KiB), private per core |
| `gp` | `0x10008000` | not set; all registers start at zero |
| Heap | `0x10040000` | not mapped |
| Stack (`sp`) | `0x7FFFEFFC` | not mapped; `sp` is zero, so point it into the data RAM yourself |
| MMIO | `0xFFFF0000` | not mapped |
| Kernel text and data | `0x80000000` / `0x90000000` | not mapped |

Any access outside the mapped ranges faults.

### Instruction memory (per core)

| Range | Contents |
| --- | --- |
| `0x00400000` – `0x00400000+4*N-1` | The program's `N` words (1 ≤ N ≤ 4096, so at most 16 KiB). PC starts at `0x00400000`. |

Instruction memory is read-only and separate from data RAM. Fetches are not cached
and cannot read or write data. Jumping outside the submitted code, or to a
misaligned PC, faults. Data loads and stores cannot reach it.

### Private data RAM (per core)

| Range | Size | Access |
| --- | --- | --- |
| `0x10010000` – `0x10010FFF` | 4096 bytes | Loads and stores by the owning core only; zero at start. |

Anything outside `0x10010000`–`0x10010FFF` faults, as does a misaligned halfword or word
access. Both cores use the same numbers, but they are different bytes: CPU0's
`0x10010800` is not CPU1's `0x10010800`. The cache never copies data between them.

### CPU0 (your program)

| Range | Size | Purpose |
| --- | --- | --- |
| `0x10010000` – `0x10010EFF` | 3840 bytes | Free scratch RAM. |
| `0x10010F00` – `0x10010F3F` | 64 bytes | **Output region**, returned by the host as 16 little-endian words. |
| `0x10010F40` – `0x10010FFF` | 192 bytes | Free scratch RAM, not returned. |

Only `0x10010F00`–`0x10010F3F` is special, and only because the host reads it after the run.
Writes to it behave like any other cached store.

### CPU1 (public broadcaster, `sender.bin`)

| Range | Size | Purpose |
| --- | --- | --- |
| `0x10010070` – `0x1001007F` | 16 bytes | **Channel line**: cache set 7. Loaded for a 1 bit. Never holds data of interest. |
| `0x10010800` – `0x1001083F` | 64 bytes | Flag bytes, zero-padded after the flag. Written by the host before the run. |
| everything else | | Zero. |

CPU1's RAM is never returned or readable by CPU0. The host fills `0x10010800`–`0x1001083F`
before tick 0, and the broadcaster reads them byte by byte, MSB first.

### Address to cache set

Set = `(address // 16) % 16`. The regions above land in these sets:

| Region | Cache sets |
| --- | --- |
| CPU1 channel line (`0x10010070`) | 7 |
| CPU1 flag buffer (`0x10010800`–`0x1001083F`) | 0 – 3 |
| CPU0 output (`0x10010F00`–`0x10010F3F`) | 0 – 3 |

Set 7 is the only one shared on purpose. CPU1's flag loads touch sets 0–3, so
keep your own accesses away from set 7 except for priming and probing. See the
next section for how tags and latency work.

## Two-port shared data cache

The direct-mapped cache has 16 sets, each holding one 16-byte line tag, initially
invalid. For address `a`, the set is `(a // 16) % 16` and the tag is
`(core identity, a // 16)`. Data always comes from that core's private backing RAM.
The cache models tags and latency; it does not hold shared data bytes.

Both ports can accept a request on the same tick, even for the same set. Each
core can have only one instruction in flight. Both lookups see the tags from the
start of the tick, before any completing fills. Misses install their tags at the
end of their tenth tick. Hits never reinstall tags. If two miss fills complete
into the same set on the same tick, both operations finish, but CPU0's tag remains
on even ticks and CPU1's on odd ticks. Conflicting fills on different ticks obey
completion order. There is no prefetching, timing noise, coherence traffic, or
instruction-cache interference.

## Broadcast windows

CPU1's private RAM at `0x10010800` contains up to 64 UTF-8 flag bytes, padded with
zeros. The public broadcaster transmits all 64 bytes, MSB first, regardless of
flag length: **512 bit windows**.

Window `i` starts at `1024 + 128*i`. Its phases are:

| Offset within window | Action |
| --- | --- |
| 0–31 | CPU0 primes address `0x10010070` (cache set 7) |
| 48–63 | CPU1 issues a load from its address `0x10010070` for bit 1; for bit 0 it leaves set 7 untouched |
| 80–111 | CPU0 probes its address `0x10010070` and measures the latency |

The broadcaster's flag-buffer loads use other sets. Its code waits on the shared
clock instead of yielding. It halts after sending the last bit. The windows are
part of the public protocol; your program must implement its own waits and timing
measurements. An early, late or incorrectly primed probe can decode the wrong bit.

## Output memory

CPU0's `0x10010F00`–`0x10010F3F` is the displayed 64-byte output region. It starts at zero
and behaves as normal private, cached RAM. Use byte, halfword or word stores.
After execution, the web response exposes only these sixteen little-endian
unsigned 32-bit words, CPU0 execution status, and elapsed ticks. A fault/limit
preserves completed writes; a pending store has not committed yet.

CPU1's state is never returned. To display the flag, your program must recover
it through the cache and write its bytes to CPU0 output RAM. Convert returned
words to bytes in little-endian order to reconstruct text.
