"""Find an ASCII string in the PE and code that references its address: findstr.py <exe> <text>"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

needle = sys.argv[2].encode('ascii')
hits = []
for name, va, vsize, roff, rsize in pedis.sections:
    blob = pedis.data[roff:roff + rsize]
    for m in re.finditer(re.escape(needle), blob):
        start = m.start()
        while start > 0 and 32 <= blob[start - 1] < 127:
            start -= 1
        end = blob.index(b'\0', m.start())
        addr = va + start
        hits.append(addr)
        print(f"{name} {addr:08x}: {blob[start:end].decode('ascii', 'replace')}")
text = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
md.skipdata = True
wanted = {f"0x{h:x}" for h in hits}
for addr, size, mnem, ops in md.disasm_lite(pedis.data[text[3]:text[3] + text[4]], text[1]):
    for w in wanted:
        if w in ops:
            print(f"  ref {addr:08x}: {mnem} {ops}")
