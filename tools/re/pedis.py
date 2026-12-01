"""Tiny PE disassembler helper: dis.py <exe> <va hex> [count] [--find-op7]"""
import struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

path = sys.argv[1]
data = open(path, 'rb').read()
pe = struct.unpack_from('<I', data, 0x3c)[0]
nsec = struct.unpack_from('<H', data, pe + 6)[0]
opt = pe + 24
image_base = struct.unpack_from('<I', data, opt + 28)[0]
sec_off = opt + struct.unpack_from('<H', data, pe + 20)[0]
sections = []
for i in range(nsec):
    s = sec_off + i * 40
    name = data[s:s+8].rstrip(b'\0').decode()
    vsize, va, rsize, roff = struct.unpack_from('<IIII', data, s + 8)
    sections.append((name, image_base + va, vsize, roff, rsize))

def va2off(va):
    for name, sva, vsize, roff, rsize in sections:
        if sva <= va < sva + max(vsize, rsize):
            return roff + (va - sva)
    raise ValueError(hex(va))

def read_u32(va):
    return struct.unpack_from('<I', data, va2off(va))[0]

md = Cs(CS_ARCH_X86, CS_MODE_32)
md.detail = False

def dis(va, count):
    off = va2off(va)
    for ins in md.disasm(data[off:off + count * 15], va):
        print(f"{ins.address:08x}: {ins.mnemonic:8} {ins.op_str}")
        count -= 1
        if count <= 0:
            break

if __name__ == '__main__':
    if sys.argv[2] == 'sections':
        for s in sections: print(s[0], hex(s[1]), hex(s[2]))
    elif sys.argv[2] == 'table':
        base = int(sys.argv[3], 16); n = int(sys.argv[4])
        for i in range(n):
            print(f"[{i:#05x}] {read_u32(base + 4*i):08x}")
    else:
        dis(int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 40)
