"""Find cmp/sub instructions with given immediates: findimm.py <exe> <imm> [imm...]"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

wanted = {int(a, 0) for a in sys.argv[2:]}
name, va, vsize, roff, rsize = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
for addr, size, mnem, ops in md.disasm_lite(pedis.data[roff:roff + rsize], va):
    if mnem in ('cmp', 'sub', 'add', 'lea'):
        m = re.search(r', (0x[0-9a-f]+)$', ops)
        if m and int(m.group(1), 0) in wanted:
            print(f"{addr:08x}: {mnem} {ops}")
