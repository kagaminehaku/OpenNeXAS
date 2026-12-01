"""Grep the whole .text disassembly: findop.py <exe> <regex>"""
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pedis
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
rx = re.compile(sys.argv[2])
name, va, vsize, roff, rsize = next(s for s in pedis.sections if s[0] == '.text')
md = Cs(CS_ARCH_X86, CS_MODE_32); md.skipdata = True
for addr, size, mnem, ops in md.disasm_lite(pedis.data[roff:roff + rsize], va):
    t = f"{mnem} {ops}"
    if rx.search(t): print(f"{addr:08x}: {t}")
