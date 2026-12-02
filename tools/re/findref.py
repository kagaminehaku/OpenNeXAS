"""Find dwords equal to a value in data sections, and code referencing it.

findref.py <exe> <value> [value ...]: with several values the code is disassembled once and each
line is prefixed with the value it matched.
"""
import os, sys, struct, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

targets = [int(a, 16) for a in sys.argv[2:]]
many = len(targets) > 1
tag = lambda t: f"{t:#x} " if many else ""
for name, va, vsize, roff, rsize in pedis.sections:
    if name in ('.rdata', '.data'):
        for i in range(0, rsize - 3, 4):
            v = struct.unpack_from('<I', pedis.data, roff + i)[0]
            if v in targets:
                print(f"{tag(v)}data {name} {va + i:08x}")
text = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
hexes = {f"0x{t:x}": t for t in targets}
pattern = re.compile(r"0x[0-9a-f]+")
for addr, size, mnem, ops in md.disasm_lite(pedis.data[text[3]:text[3] + text[4]], text[1]):
    for h in pattern.findall(ops):
        if h in hexes:
            print(f"{tag(hexes[h])}code {addr:08x}: {mnem} {ops}")
            break
