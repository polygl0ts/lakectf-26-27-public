"""Bounded RV32I interpreter with cycle CSR reads and a small ECALL environment."""
import struct
import time
from pathlib import Path

MAX_CODE = 16384
MAX_CYCLES = 100000
TEXT_BASE = 0x00400000   # RARS default: first instruction, initial PC
DATA_BASE = 0x10010000   # first byte of each core's private data RAM
OUTPUT_OFFSET = 0xf00   # output region offset within RAM (0x10010F00)
OUTPUT_SIZE = 64
MASK = 0xffffffff
WORD = struct.Struct('<I')
R_OPS = {0: 'add', 1: 'sll', 2: 'slt', 3: 'sltu', 4: 'xor', 5: 'srl', 6: 'or', 7: 'and'}
I_OPS = {0: 'addi', 2: 'slti', 3: 'sltiu', 4: 'xori', 6: 'ori', 7: 'andi'}
BRANCHES = {0: 'beq', 1: 'bne', 4: 'blt', 5: 'bge', 6: 'bltu', 7: 'bgeu'}
LOADS = {0: 'lb', 1: 'lh', 2: 'lw', 4: 'lbu', 5: 'lhu'}
STORES = {0: 'sb', 1: 'sh', 2: 'sw'}


class Fault(ValueError):
    pass


def signed(value, bits=32):
    return (value & ((1 << (bits - 1)) - 1)) - (value & (1 << (bits - 1)))


def decode(code):
    """Decode real instruction words. ECALL permissions are checked at runtime."""
    if not code or len(code) > MAX_CODE or len(code) % 4:
        raise Fault('invalid program length')
    program = []
    for pc in range(0, len(code), 4):
        word, = WORD.unpack_from(code, pc)
        op, rd = word & 127, (word >> 7) & 31
        f3, rs1, rs2, f7 = (word >> 12) & 7, (word >> 15) & 31, (word >> 20) & 31, word >> 25
        imm, name = signed(word >> 20, 12), None
        if op == 0x33:
            if f7 == 0: name = R_OPS.get(f3)
            elif f7 == 0x20: name = {0: 'sub', 5: 'sra'}.get(f3)
        elif op == 0x13:
            name = I_OPS.get(f3)
            if f3 == 1 and f7 == 0: name, imm = 'slli', rs2
            elif f3 == 5 and f7 in (0, 0x20): name, imm = ('srli' if f7 == 0 else 'srai'), rs2
        elif op == 3: name = LOADS.get(f3)
        elif op == 0x23:
            name = STORES.get(f3)
            imm = signed(((word >> 25) << 5) | ((word >> 7) & 31), 12)
        elif op == 0x63:
            name = BRANCHES.get(f3)
            imm = signed(((word >> 31) << 12) | (((word >> 7) & 1) << 11) |
                         (((word >> 25) & 63) << 5) | (((word >> 8) & 15) << 1), 13)
        elif op in (0x37, 0x17): name, imm = ('lui' if op == 0x37 else 'auipc'), word & 0xfffff000
        elif op == 0x6f:
            name = 'jal'
            imm = signed(((word >> 31) << 20) | (((word >> 12) & 255) << 12) |
                         (((word >> 20) & 1) << 11) | (((word >> 21) & 1023) << 1), 21)
        elif op == 0x67 and f3 == 0: name = 'jalr'
        elif word == 0x73: name = 'ecall'
        elif word == 0x100073: name = 'ebreak'
        elif op == 0x73 and f3 == 2 and rs1 == 0 and word >> 20 in (0xc00, 0xc80):
            name, imm = ('rdcycle' if word >> 20 == 0xc00 else 'rdcycleh'), 0
        elif op == 0x0f and f3 == 0 and word >> 28 == 0:
            # Base FENCE ignores reserved rd/rs1 fields, as specified by RV32I.
            name, imm = 'fence', (word >> 20) & 255
        if name is None:
            raise Fault('unsupported RISC-V instruction at 0x%x' % (TEXT_BASE + pc))
        if name in BRANCHES.values() or name == 'jal':
            target = pc + imm
            if target % 4 or not 0 <= target < len(code):
                raise Fault('invalid branch target')
        program.append((name, rd, rs1, rs2, imm))
    return program


class Cache:
    def __init__(self):
        self.tags = [None] * 16

    @staticmethod
    def lookup(snapshot, pid, address):
        line = address // 16
        index = line % 16
        tag = (pid, line)
        return (1 if snapshot[index] == tag else 10), index, tag

    def fill(self, fills, clock):
        for index in {item[0] for item in fills}:
            candidates = [tag for target, tag in fills if target == index]
            winner = next((tag for tag in candidates if tag[0] == clock % 2), candidates[0])
            self.tags[index] = winner


class CPU:
    def __init__(self, code, pid):
        self.program = decode(code)
        self.pid = pid
        self.regs = [0] * 32
        self.memory = bytearray(4096)
        self.pc = TEXT_BASE
        self.pending = None
        self.halted = False
        self.fault = None
        self.retired = 0

    def issue(self, clock, snapshot):
        """Prepare one instruction using only this tick's starting state."""
        if self.halted or self.fault or self.pending is not None:
            return
        if self.pc % 4 or not 0 <= self.pc - TEXT_BASE < len(self.program) * 4:
            raise Fault('instruction pointer out of range or misaligned')
        name, rd, rs1, rs2, imm = self.program[(self.pc - TEXT_BASE) // 4]
        r = self.regs
        x, y = r[rs1], r[rs2]
        value, cost, fill, store = None, 1, None, None
        next_pc, halt = self.pc + 4, False
        if name in ('lui', 'auipc'):
            value = imm if name == 'lui' else self.pc + imm
        elif name in ('add', 'addi'):
            value = x + (imm if name == 'addi' else y)
        elif name == 'sub':
            value = x - y
        elif name in ('sll', 'slli'):
            value = x << ((imm if name == 'slli' else y) & 31)
        elif name in ('srl', 'srli'):
            value = x >> ((imm if name == 'srli' else y) & 31)
        elif name in ('sra', 'srai'):
            value = signed(x) >> ((imm if name == 'srai' else y) & 31)
        elif name in ('slt', 'slti'):
            value = int(signed(x) < (imm if name == 'slti' else signed(y)))
        elif name in ('sltu', 'sltiu'):
            value = int(x < ((imm & MASK) if name == 'sltiu' else y))
        elif name in ('xor', 'xori'):
            value = x ^ (imm if name == 'xori' else y)
        elif name in ('or', 'ori'):
            value = x | (imm if name == 'ori' else y)
        elif name in ('and', 'andi'):
            value = x & (imm if name == 'andi' else y)
        elif name in LOADS.values() or name in STORES.values():
            address = (x + imm) & MASK
            size = {'lb': 1, 'lbu': 1, 'lh': 2, 'lhu': 2, 'lw': 4,
                    'sb': 1, 'sh': 2, 'sw': 4}[name]
            offset = address - DATA_BASE
            if address % size or not 0 <= offset <= len(self.memory) - size:
                raise Fault('memory address out of range or misaligned')
            cost, index, tag = Cache.lookup(snapshot, self.pid, address)
            if cost == 10:
                fill = (index, tag)
            if name in LOADS.values():
                value = int.from_bytes(self.memory[offset:offset + size], 'little',
                                       signed=name in ('lb', 'lh', 'lw'))
            else:
                store = (offset, (y & ((1 << (size * 8)) - 1)).to_bytes(size, 'little'))
        elif name in BRANCHES.values():
            take = {'beq': x == y, 'bne': x != y, 'blt': signed(x) < signed(y),
                    'bge': signed(x) >= signed(y), 'bltu': x < y, 'bgeu': x >= y}[name]
            if take:
                next_pc = self.pc + imm
        elif name in ('jal', 'jalr'):
            target = self.pc + imm if name == 'jal' else ((x + imm) & MASK) & ~1
            if target % 4 or not 0 <= target - TEXT_BASE < len(self.program) * 4:
                raise Fault('invalid jump target')
            value, next_pc = self.pc + 4, target
        elif name == 'rdcycle':
            value = clock & MASK
        elif name == 'rdcycleh':
            value = (clock >> 32) & MASK
        elif name == 'ebreak':
            raise Fault('breakpoint')
        elif name == 'ecall':
            if r[17] != 1:
                raise Fault('unsupported environment call')
            halt = True
        self.pending = (clock + cost - 1, rd, value, next_pc, halt, store, fill)

    def commit(self, clock):
        if self.pending is None or self.pending[0] != clock:
            return None
        _, rd, value, self.pc, self.halted, store, fill = self.pending
        if value is not None and rd:
            self.regs[rd] = value & MASK
        if store is not None:
            address, data = store
            self.memory[address:address + len(data)] = data
        self.regs[0] = 0
        self.pending = None
        self.retired += 1
        return fill


class Machine:
    """A shared clock with separate issue and commit phases for both cores."""
    def __init__(self, program, broadcaster, flag=b'', issue_order=(0, 1)):
        if len(flag) > 64:
            raise ValueError('flag must fit in 64 UTF-8 bytes')
        if sorted(issue_order) != [0, 1]:
            raise ValueError('invalid core order')
        self.cores = (CPU(program, 0), CPU(broadcaster, 1))
        self.cores[1].memory[0x800:0x800 + len(flag)] = flag
        self.cache = Cache()
        self.clock = 0
        self.issue_order = issue_order

    def tick(self):
        snapshot = tuple(self.cache.tags)
        for index in self.issue_order:
            core = self.cores[index]
            try:
                core.issue(self.clock, snapshot)
            except Fault as exc:
                core.fault = str(exc)
        fills = []
        for core in self.cores:
            fill = core.commit(self.clock)
            if fill is not None:
                fills.append(fill)
        self.cache.fill(fills, self.clock)
        self.clock += 1

    def result(self, status, error=None):
        output = self.cores[0].memory[OUTPUT_OFFSET:OUTPUT_OFFSET + OUTPUT_SIZE]
        result = {'status': status, 'cycles': self.clock,
                  'output': list(struct.unpack('<16I', output))}
        if error:
            result['error'] = error
        return result

    def run(self, max_cycles=MAX_CYCLES, wall_seconds=2):
        deadline = time.monotonic() + wall_seconds
        for _ in range(max_cycles):
            if self.clock % 256 == 0 and time.monotonic() >= deadline:
                return self.result('limit', 'execution deadline reached')
            self.tick()
            if self.cores[0].fault:
                return self.result('fault', self.cores[0].fault)
            if self.cores[0].halted:
                return self.result('halted')
            if self.cores[1].fault:
                return self.result('error', 'broadcaster failed')
        return self.result('limit', 'simulated cycle limit reached')


def broadcaster_bytes():
    return (Path(__file__).resolve().parent.parent / 'sender' / 'sender.bin').read_bytes()


def run_program(code, flag=b'', broadcaster=None):
    if isinstance(flag, str):
        flag = flag.encode('utf-8')
    machine = Machine(code, broadcaster_bytes() if broadcaster is None else broadcaster, flag)
    return machine.run()
