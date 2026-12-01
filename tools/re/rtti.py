"""rtti.py <exe> [vtable va hex...]: the MSVC RTTI class name of vtables (vtable[-1] -> complete object
locator -> type descriptor ".?AVName@@"). Without addresses: every vtable found that way."""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis

def u32(va):
    try: return pedis.read_u32(va)
    except Exception: return None

def name_of(vt):
    col = u32(vt - 4)
    if col is None: return None
    td = u32(col + 12)
    if td is None or u32(col) != 0: return None
    try:
        o = pedis.va2off(td + 8)
    except Exception:
        return None
    s = pedis.data[o:o + 200].split(b'\0')[0]
    return s.decode('ascii', 'replace') if s.startswith(b'.?A') else None

if __name__ == '__main__':
    want = [int(a, 16) for a in sys.argv[2:]]
    if want:
        for vt in want: print(f"{vt:08x} {name_of(vt)}")
    else:
        for name, va, vsize, roff, rsize in pedis.sections:
            if name != '.rdata': continue
            for i in range(0, rsize - 4, 4):
                n = name_of(va + i + 4)
                if n: print(f"{va + i + 4:08x} {n}")
