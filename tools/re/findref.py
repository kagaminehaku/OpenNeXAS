"""Find dwords equal to a value in data sections, and code referencing it: findref.py <exe> <value>"""
import os, sys, struct, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

target = int(sys.argv[2], 16)
for name, va, vsize, roff, rsize in pedis.sections:
    if name in ('.rdata', '.data'):
        for i in range(0, rsize - 3, 4):
            if struct.unpack_from('<I', pedis.data, roff + i)[0] == target:
                print(f"data {name} {va + i:08x}")
text = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
h = f"0x{target:x}"
for addr, size, mnem, ops in md.disasm_lite(pedis.data[text[3]:text[3] + text[4]], text[1]):
    if h in ops:
        print(f"code {addr:08x}: {mnem} {ops}")
