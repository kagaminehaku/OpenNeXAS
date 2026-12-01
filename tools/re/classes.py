"""classes.py <exe> <builtin id hex>...: for each builtin, the classes its handler creates.

Follows the dispatcher slot ([0x440cf0 + id*4], まじこい.exe) through calls up to a few levels deep
and lists every vtable stored (mov dword ptr [reg], imm) whose MSVC RTTI name is known (rtti.py),
with the function that stores it. Use --table <va> for another exe's dispatcher table."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
import rtti
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

args = sys.argv[2:]
table = 0x440cf0
if '--table' in args:
    i = args.index('--table')
    table = int(args[i + 1], 16)
    del args[i:i + 2]
md = Cs(CS_ARCH_X86, CS_MODE_32)
md.skipdata = True
text = next(s for s in pedis.sections if s[0] == '.text')


def body(fn, limit=600):
    """Instructions of a function from its start to the first ret (or a jmp back to the dispatcher)."""
    o = pedis.va2off(fn)
    out = []
    for a, size, m, ops in md.disasm_lite(pedis.data[o:o + limit * 8], fn):
        out.append((a, m, ops))
        if m == 'ret' or len(out) >= limit:
            break
        if m == 'jmp' and ops.startswith('0x') and int(ops, 16) in (0x43d8b4, 0x43d74d, 0x43d99a, 0x43d875):
            break
    return out


def walk(fn, depth, seen, found):
    if fn in seen or depth < 0:
        return
    seen.add(fn)
    for a, m, ops in body(fn):
        mm = re.match(r'dword ptr \[(e..)(?: \+ 0x[0-9a-f]+)?\], (0x[0-9a-f]{6})$', ops)
        if m == 'mov' and mm:
            name = rtti.name_of(int(mm.group(2), 16))
            if name:
                found.append((fn, a, name))
        if m == 'call' and ops.startswith('0x'):
            t = int(ops, 16)
            if text[1] <= t < text[1] + text[2]:
                walk(t, depth - 1, seen, found)


for arg in args:
    bid = int(arg, 16)
    h = pedis.read_u32(table + bid * 4)
    found = []
    walk(h, 3, set(), found)
    names = []
    for fn, a, n in found:
        n = n[4:-2] if n.startswith('.?AV') else n
        if n not in names:
            names.append(n)
    print(f"0x{bid:03x} {h:08x}: {', '.join(names) if names else '-'}")
