"""sysdat.py <exe> <System.dat> <out.txt> [struct va hex]: each System.dat column's address and the code using it.

The exe copies System.dat column by column into one struct (strings as 0x1c-byte std::string,
numbers 4 bytes; まじこい.exe: 0x64a658, filled by 0x411d60), so every column has a fixed address.
Find the struct of another exe from the code after its "System.dat" string (findstr.py). The
output is what ctx.py --cols reads to name the columns in a disassembly."""
import os, sys, struct, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
d = open(sys.argv[2], 'rb').read()
n = struct.unpack_from('<i', d, 0)[0]
types = struct.unpack_from(f'<{n}i', d, 4)
pos = 4 + 4 * n
vals = []
for t in types:
    if t == 1:
        e = d.index(b'\0', pos); vals.append(d[pos:e].decode('cp932', 'replace')); pos = e + 1
    else:
        vals.append(struct.unpack_from('<i', d, pos)[0]); pos += 4
base = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x64a658
addr = []
for t in types:
    addr.append(base); base += 0x1c if t == 1 else 4
name, va, vsize, roff, rsize = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32); md.skipdata = True
refs = {}
lo, hi = addr[0], base
for a, size, m, o in md.disasm_lite(pedis.data[roff:roff + rsize], va):
    for x in re.findall(r'0x([0-9a-f]{6})\b', o):
        v = int(x, 16)
        if lo <= v < hi:
            refs.setdefault(v, []).append(f"{a:08x} {m} {o}")
with open(sys.argv[3], 'w', encoding='utf-8') as f:
    for i, (t, v, ad) in enumerate(zip(types, vals, addr)):
        r = refs.get(ad, [])
        f.write(f"[{i:3}] {ad:08x} {'str' if t == 1 else 'int'} {v!r:30} refs {len(r)}\n")
        for x in r[:6]: f.write(f"        {x}\n")
print(n, "columns, struct ends at", hex(base))
