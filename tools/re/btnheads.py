"""Button.dat entry heads: btnheads.py <exe>

まじこい.exe's system init (0x4026a0) fills a local array of 200 Button entries (0x48 bytes each,
at esp + 0x24 when it is copied, 0x40776b) one store at a time; their first five dwords become the
heads of Button.dat rows 0-199 (+0 kind: 12 CButton / 13 CSlider, +4, +8, +0xc the setting's
address, +0x10 its maximum). This walks the code from the function's start to the copy in address
order (the stores are straight-line code), tracking esp and the constant registers, and prints the
head of every row that gets one.
"""
import re
import sys

from capstone import Cs, CS_ARCH_X86, CS_MODE_32

sys.path.insert(0, __file__.rsplit('\\', 1)[0].rsplit('/', 1)[0])
import pedis  # noqa: E402

START, COPY, BASE_DISP, ENTRY, ROWS = 0x4026a0, 0x40776b, 0x24, 0x48, 200

md = Cs(CS_ARCH_X86, CS_MODE_32)


def ret_size(target):
    """Bytes the callee pops (its first ret)."""
    off = pedis.va2off(target)
    for ins in md.disasm(pedis.data[off:off + 0x4000], target):
        if ins.mnemonic == 'ret':
            return int(ins.op_str, 0) if ins.op_str else 0
    return 0


def main():
    regs = {}
    esp = 0
    stores = []  # (frame address, value)
    rets = {}
    off = pedis.va2off(START)
    for ins in md.disasm(pedis.data[off:off + (COPY - START) + 16], START):
        if ins.address >= COPY:
            break
        m, op = ins.mnemonic, ins.op_str
        if m == 'push':
            esp -= 4
            continue
        if m == 'pop':
            esp += 4
            regs.pop(op, None)
            continue
        if m == 'call':
            target = op
            if target.startswith('0x'):
                t = int(target, 16)
                if t not in rets:
                    rets[t] = ret_size(t)
                esp += rets[t]
            for r in ('eax', 'ecx', 'edx'):
                regs.pop(r, None)
            continue
        if m in ('add', 'sub') and op.startswith('esp, '):
            n = int(op[5:], 0)
            esp += n if m == 'add' else -n
            continue
        mm = re.fullmatch(r'dword ptr \[esp \+ (0x[0-9a-f]+|\d+)\], (.+)', op)
        if m == 'mov' and mm:
            src = mm.group(2)
            if src.startswith('0x') or src.lstrip('-').isdigit():
                val = int(src, 0) & 0xffffffff
            else:
                val = regs.get(src)
            stores.append((esp + int(mm.group(1), 0), val, ins.address))
            continue
        mr = re.fullmatch(r'(e[abcd]x|e[sd]i|ebp), (.+)', op)
        if mr:
            dst, src = mr.groups()
            if m == 'mov':
                if src.startswith('0x') or src.lstrip('-').isdigit():
                    regs[dst] = int(src, 0) & 0xffffffff
                elif src in regs:
                    regs[dst] = regs[src]
                else:
                    regs.pop(dst, None)
            elif m == 'xor' and src == dst:
                regs[dst] = 0
            elif m == 'or' and src == '0xffffffff':
                regs[dst] = 0xffffffff
            elif m == 'lea':
                ml = re.fullmatch(r'\[(e[abcd]x|e[sd]i|ebp) ([+-]) (0x[0-9a-f]+|\d+)\]', src)
                if ml and ml.group(1) in regs:
                    n = int(ml.group(3), 0)
                    regs[dst] = (regs[ml.group(1)] + (n if ml.group(2) == '+' else -n)) & 0xffffffff
                else:
                    regs.pop(dst, None)
            else:
                regs.pop(dst, None)
        elif m in ('inc', 'dec') and op in ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp'):
            if op in regs:
                regs[op] = (regs[op] + (1 if m == 'inc' else -1)) & 0xffffffff
    base = esp + BASE_DISP
    heads = {}
    for addr, val, at in stores:
        rel = addr - base
        if 0 <= rel < ENTRY * ROWS and rel % ENTRY < 0x14:
            heads.setdefault(rel // ENTRY, {})[rel % ENTRY] = (val, at)
    for row in sorted(heads):
        h = heads[row]
        cells = []
        for f in range(0, 0x14, 4):
            v = h.get(f)
            cells.append('?' if v is None else ('reg?' if v[0] is None else hex(v[0])))
        print(f"{row:3}: " + ' '.join(cells))


if __name__ == '__main__':
    main()
