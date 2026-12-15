from pathlib import Path
import struct
import sys
import time
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'deploy'))
from gnu import assemble
from programs import OUTPUT_EXAMPLE, RECEIVER
from vm.machine import CPU, DATA_BASE, TEXT_BASE, Fault, Machine, broadcaster_bytes, run_program

HALT = assemble('li a7, 1\necall')
LINE = DATA_BASE // 16   # cache line number of the first data byte


class MachineTests(unittest.TestCase):
    def machine(self, source, other='li a7, 1\necall', **kwargs):
        m = Machine(assemble(source), assemble(other), **kwargs)
        for core in m.cores:
            core.regs[5] = DATA_BASE   # x5 = start of RAM, so tests can use 0(x5)
        return m

    def test_both_cores_retire_one_instruction_per_tick(self):
        source = 'addi x1, x1, 1\naddi x2, x1, 1\nli a7, 1\necall'
        m = self.machine(source, source)
        m.tick()
        self.assertEqual([c.regs[1] for c in m.cores], [1, 1])
        self.assertEqual([c.retired for c in m.cores], [1, 1])
        m.tick()
        self.assertEqual([c.regs[2] for c in m.cores], [2, 2])
        self.assertEqual(m.clock, 2)

    def test_miss_stalls_only_requester_and_commits_after_ten_ticks(self):
        m = self.machine('lbu x1, 0(x5)\nli a7, 1\necall', '\n'.join(['addi x2, x2, 1'] * 12) + '\nli a7, 1\necall')
        m.cores[0].memory[0] = 0xab
        for _ in range(9):
            m.tick()
        self.assertEqual(m.cores[0].pc, TEXT_BASE)
        self.assertEqual(m.cores[0].regs[1], 0)
        self.assertIsNone(m.cache.tags[0])
        self.assertEqual(m.cores[1].regs[2], 9)
        m.tick()
        self.assertEqual(m.cores[0].regs[1], 0xab)
        self.assertEqual(m.cores[0].pc, TEXT_BASE + 4)
        self.assertEqual(m.cache.tags[0], (0, LINE))
        self.assertEqual(m.cores[1].regs[2], 10)

    def test_private_memories_cannot_read_or_overwrite_each_other(self):
        source = 'li x1, 0x10010800\nlbu x2, 0(x1)\nli x3, 99\nsb x3, 0(x1)\nli a7, 1\necall'
        m = self.machine(source, source)
        self.assertIsNot(m.cores[0].memory, m.cores[1].memory)
        m.cores[0].memory[0x800] = 11
        m.cores[1].memory[0x800] = 22
        m.run()
        self.assertEqual([c.regs[2] for c in m.cores], [11, 22])
        self.assertEqual(m.cores[0].memory[0x800], 99)
        self.assertEqual(m.cores[1].memory[0x800], 99)
        # A CPU0 store must not alter the broadcaster's secret.
        m = self.machine(source, 'loop: j loop', flag=b'secret')
        m.run()
        self.assertEqual(m.cores[1].memory[0x800:0x806], b'secret')

    def test_two_port_hits_and_miss_conflict_parity(self):
        for start in (0, 1):
            for order in ((0, 1), (1, 0)):
                m = self.machine('lbu x1, 0(x5)\nli a7, 1\necall', 'lbu x1, 0(x5)\nli a7, 1\necall', issue_order=order)
                m.clock = start
                for _ in range(10):
                    m.tick()
                self.assertEqual([c.retired for c in m.cores], [1, 1])
                self.assertEqual(m.cache.tags[0], ((start + 9) % 2, LINE))
        m = self.machine('lbu x1, 0(x5)\nli a7, 1\necall', 'lbu x1, 16(x5)\nli a7, 1\necall')
        m.cache.tags[0], m.cache.tags[1] = (0, LINE), (1, LINE + 1)
        m.tick()
        self.assertEqual([c.retired for c in m.cores], [1, 1])

    def test_hit_does_not_reinstall_tag_after_other_core_fill(self):
        m = self.machine('lbu x1, 0(x5)\nli a7, 1\necall', 'nop\nlbu x1, 0(x5)\nli a7, 1\necall')
        m.cache.tags[0] = (1, LINE)
        m.tick()  # CPU0 miss will complete at tick 9.
        for _ in range(8):
            m.tick()
        m.cores[1].pc = TEXT_BASE + 4
        m.cores[1].halted = False
        m.cores[1].pending = None
        m.tick()  # CPU1 hits old tag while CPU0's fill completes.
        self.assertEqual(m.cache.tags[0], (0, LINE))

    def test_clock_reads_same_global_tick_and_counts_stalls(self):
        source = 'rdcycle x1\nlbu x2, 0(x5)\nrdcycle x3\nli a7, 1\necall'
        for hit, expected in ((False, 11), (True, 2)):
            m = self.machine(source, 'rdcycle x1\nloop: j loop')
            if hit:
                m.cache.tags[0] = (0, LINE)
            m.run()
            self.assertEqual(m.cores[0].regs[3] - m.cores[0].regs[1], expected)
            self.assertEqual([c.regs[1] for c in m.cores], [0, 0])
        m = self.machine('rdcycle x1\nrdcycleh x2\nli a7, 1\necall')
        m.clock = 0x100000005
        m.run()
        self.assertEqual(m.cores[0].regs[1:3], [5, 1])

    def test_instruction_effects_commit_only_at_tick_end(self):
        core = CPU(assemble('li x1, 42\nli a7, 1\necall'), 0)
        core.issue(0, (None,) * 16)
        self.assertEqual(core.regs[1], 0)
        self.assertEqual(core.pc, TEXT_BASE)
        core.commit(0)
        self.assertEqual(core.regs[1], 42)
        self.assertEqual(core.pc, TEXT_BASE + 4)

    def test_flag_recovery_and_evaluation_order(self):
        code = assemble(RECEIVER)
        for flag in (b'EPFL{sample_monkey_cpu}', bytes(range(64)), b'\x00\xff\x80', b''):
            m = Machine(code, broadcaster_bytes(), flag)
            result = m.run()
            self.assertEqual(result['status'], 'halted', result)
            self.assertEqual(struct.pack('<16I', *result['output']), flag.ljust(64, b'\0'))
            if flag.startswith(b'EPFL'):
                reverse = Machine(code, broadcaster_bytes(), flag, issue_order=(1, 0)).run()
                self.assertEqual(result, reverse)

    def test_output_example_and_fresh_state(self):
        code = assemble(OUTPUT_EXAMPLE)
        r = run_program(code)
        self.assertEqual(r['status'], 'halted')
        self.assertEqual(r['output'], [0x12345678, 0x00434241] + [0] * 14)
        self.assertEqual(run_program(HALT)['output'], [0] * 16)
        self.assertEqual(set(r), {'status', 'cycles', 'output'})

    def test_signed_loads_stores_zero_register_and_integer_semantics(self):
        m = self.machine('''
li x1, 0x10010070
li x2, 0x89abcdef
sw x2, 0(x1)
lb x3, 0(x1)
lbu x4, 0(x1)
lh x5, 0(x1)
lhu x6, 0(x1)
lw x7, 0(x1)
li x0, -1
li x28, -1
addi x29, x28, 1
srai x30, x28, 31
sltu x31, x29, x28
li a7, 1\necall
''')
        m.run()
        self.assertEqual(m.cores[0].regs[3:8], [0xffffffef, 0xef, 0xffffcdef, 0xcdef, 0x89abcdef])
        self.assertEqual(m.cores[0].regs[0], 0)
        self.assertEqual(m.cores[0].regs[29:32], [0, 0xffffffff, 1])

    def test_fault_output_is_preserved_and_old_ecalls_rejected(self):
        for call in (0, 2, 99):
            m = self.machine('li x1, 0x10010F00\nli x2, 42\nsw x2, 0(x1)\nli a7, %d\necall' % call)
            result = m.run()
            self.assertEqual(result['status'], 'fault')
            self.assertEqual(result['output'][0], 42)
        for source in ('li x1, 0x10011000\nlbu x0, 0(x1)', 'lbu x1, 0(x0)', 'li x1, 1\nlw x2, 0(x1)', 'ebreak', 'nop'):
            self.assertEqual(self.machine(source).run()['status'], 'fault')
        for code in (b'', b'\x00', b'\0' * 16388, bytes.fromhex('ffffffff')):
            with self.assertRaises(Fault):
                Machine(code, HALT)

    def test_cycle_and_wall_limits(self):
        m = self.machine('loop: j loop')
        r = m.run(max_cycles=100)
        self.assertEqual((r['status'], r['cycles']), ('limit', 100))
        self.assertEqual(self.machine('loop: j loop').run(wall_seconds=0)['cycles'], 0)
        with self.assertRaises(ValueError):
            self.machine('li a7, 1\necall', flag=b'x' * 65)


if __name__ == '__main__':
    unittest.main()
