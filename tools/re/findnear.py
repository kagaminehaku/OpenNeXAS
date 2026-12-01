"""findnear.py <exe> <a> <b> [window]: places where immediate/displacement a and b appear within window instructions"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
a, b = int(sys.argv[2], 0), int(sys.argv[3], 0)
win = int(sys.argv[4]) if len(sys.argv) > 4 else 12
name, va, vsize, roff, rsize = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32); md.skipdata = True
ins = list(md.disasm_lite(pedis.data[roff:roff + rsize], va))
def nums(ops): return {int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', ops)}
for i, (addr, size, m, o) in enumerate(ins):
    if a in nums(o):
        for j in range(max(0, i - win), min(len(ins), i + win)):
            if b in nums(ins[j][3]):
                print(f"{addr:08x}: {m} {o}   ~ {ins[j][0]:08x}: {ins[j][2]} {ins[j][3]}")
                break
