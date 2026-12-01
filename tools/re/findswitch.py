"""List indirect jmp/call through [reg*4 + table] with the nearest preceding cmp bound: findswitch.py <exe> <minbound>"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

lo = int(sys.argv[2], 0)
name, va, vsize, roff, rsize = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
code = pedis.data[roff:roff + rsize]
recent = []
for addr, size, mnem, ops in md.disasm_lite(code, va):
    recent.append((addr, mnem, ops))
    if len(recent) > 12:
        recent.pop(0)
    if mnem in ('jmp', 'call', 'mov') and re.search(r'\*4 \+ 0x[0-9a-f]{6}\]', ops):
        bound = None
        for a, m, o in reversed(recent[:-1]):
            if m == 'cmp':
                mm = re.search(r', (0x[0-9a-f]+|\d+)$', o)
                if mm:
                    bound = int(mm.group(1), 0)
                break
        if bound is not None and bound >= lo:
            print(f"{addr:08x}: {mnem} {ops}   bound {bound:#x}")
