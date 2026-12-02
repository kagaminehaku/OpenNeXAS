"""clean.py <exe> <va> [count]: disassembly from va with MSVC's checked-iterator noise removed.

Drops the bounds checks the exe repeats around every vector access: the size division
(mov eax, 0x38e38e39 / 0x2e8ba2e9 ...; imul; sar; shr 0x1f; add), the compare and jump before
`call 0x4a573a` (_invalid_parameter), the call itself and int3 padding. Stops after `count`
instructions (default 300) or at the first ret followed by int3 padding.
"""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

va = int(sys.argv[2], 0)
count = int(sys.argv[3]) if len(sys.argv) > 3 else 300
md = Cs(CS_ARCH_X86, CS_MODE_32)
code = pedis.data[pedis.va2off(va):pedis.va2off(va) + count * 8]
ins = []
for i in md.disasm(code, va):
    ins.append(i)
    if len(ins) >= count:
        break

drop = set()
for k, i in enumerate(ins):
    if i.mnemonic == 'int3':
        drop.add(k)
    if i.mnemonic == 'call' and i.op_str == '0x4a573a':
        drop.add(k)
        # the compare / jump guarding it
        for j in (k - 1, k - 2):
            if j >= 0 and (ins[j].mnemonic in ('jb', 'jbe', 'jae', 'ja', 'jne', 'je') or ins[j].mnemonic == 'cmp' or ins[j].mnemonic == 'test'):
                drop.add(j)
    if i.mnemonic == 'mov' and re.match(r'eax, 0x(38e38e39|2e8ba2e9|66666667|55555556|24924925|4ec4ec4f|1b4e81b5|92492493)$', i.op_str):
        # size = (end - begin) / sizeof: mov eax, magic; imul r; sar edx, n; mov eax, edx; shr eax, 0x1f; add eax, edx
        seq = ins[k:k + 7]
        names = [x.mnemonic for x in seq]
        if names[:2] == ['imul'] or (len(names) > 1 and names[1] == 'imul'):
            n = 2
            while n < len(seq) and seq[n].mnemonic in ('sar', 'mov', 'shr', 'add') and n < 6:
                n += 1
            # only when the result is compared next (a bounds check)
            if k + n < len(ins) and ins[k + n].mnemonic == 'cmp':
                drop.update(range(k, k + n))
                # the subtraction that made the byte size, just before
                for j in (k - 1, k - 2, k - 3):
                    if j >= 0 and ins[j].mnemonic in ('sub',) and 'dword ptr [0x' in ins[j].op_str:
                        drop.add(j)
for k, i in enumerate(ins):
    if k in drop:
        continue
    print(f"{i.address:08x}: {i.mnemonic:8} {i.op_str}")
    if i.mnemonic == 'ret' and k + 1 < len(ins) and ins[k + 1].mnemonic == 'int3':
        break
