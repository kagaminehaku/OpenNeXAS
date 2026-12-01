"""imports.py <exe> [iat va hex...]: the imported functions by IAT address (all, or the ones asked)"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
d = pedis.data
pe = struct.unpack_from('<I', d, 0x3c)[0]
opt = pe + 24
imp_rva = struct.unpack_from('<I', d, opt + 104)[0]
names = {}
desc = pedis.va2off(pedis.image_base + imp_rva)
while True:
    ilt, _, _, name_rva, iat = struct.unpack_from('<IIIII', d, desc)
    if not name_rva: break
    o = pedis.va2off(pedis.image_base + name_rva)
    dll = d[o:d.index(b'\0', o)].decode()
    i = 0
    src = ilt or iat
    while True:
        v = struct.unpack_from('<I', d, pedis.va2off(pedis.image_base + src) + i * 4)[0]
        if not v: break
        if v & 0x80000000: fn = f"#{v & 0xffff}"
        else:
            o = pedis.va2off(pedis.image_base + v) + 2
            fn = d[o:d.index(b'\0', o)].decode()
        names[pedis.image_base + iat + i * 4] = f"{dll}!{fn}"
        i += 1
    desc += 20
want = [int(a, 16) for a in sys.argv[2:]]
for va in (want or sorted(names)):
    print(f"{va:08x} {names.get(va, '?')}")
