"""Compile test snippets through the same GNU Makefile used by players."""
from functools import lru_cache
from pathlib import Path
import subprocess
import tempfile

MAKEFILE = Path(__file__).resolve().parent.parent / 'template/Makefile'


@lru_cache(maxsize=128)
def assemble(source):
    with tempfile.TemporaryDirectory(prefix='monkey-test-') as directory:
        assembly = Path(directory) / 'program.asm'
        binary = Path(directory) / 'program.bin'
        assembly.write_text('.section .text\n' + source + '\n', encoding='utf-8')
        subprocess.run(['make', '-s', '-f', str(MAKEFILE),
                        'SOURCE=' + str(assembly), 'OUTPUT=' + str(binary), 'ENTRY=0x400000'],
                       check=True, capture_output=True, text=True)
        return binary.read_bytes()
