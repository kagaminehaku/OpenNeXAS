"""ctx.py <exe> <va> [before] [after] [--cols sysdat.txt]: instructions around an address, System.dat columns named (map from sysdat.py)"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
cols = {}
args = [a for a in sys.argv if a != '--cols']
colfile = sys.argv[sys.argv.index('--cols') + 1] if '--cols' in sys.argv else None
if colfile: args.remove(colfile)
sys.argv = args
for line in (open(colfile, encoding='utf-8') if colfile else []):
    m = re.match(r'\[\s*(\d+)\] ([0-9a-f]{8}) \w+ (.*?) refs', line)
    if m: cols[int(m.group(2), 16)] = f"col{m.group(1)}={m.group(3).strip()}"
va = int(sys.argv[2], 16); before = int(sys.argv[3]) if len(sys.argv) > 3 else 20; after = int(sys.argv[4]) if len(sys.argv) > 4 else 20
start = va - before * 4
md = Cs(CS_ARCH_X86, CS_MODE_32); md.skipdata = True
ins = list(md.disasm_lite(pedis.data[pedis.va2off(start):pedis.va2off(start) + (before + after) * 8], start))
idx = next((i for i, x in enumerate(ins) if x[0] >= va), 0)
for a, s, m, o in ins[max(0, idx - before):idx + after]:
    note = ' '.join(cols[int(x, 16)] for x in re.findall(r'0x([0-9a-f]{6})\b', o) if int(x, 16) in cols)
    print(f"{'>' if a == va else ' '}{a:08x}: {m:6} {o:40} {note}")
