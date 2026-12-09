"""vtable_match.py <bsim folder> <exe A> <exe B>: classes the two exes share by MSVC RTTI name and
how similar their virtual functions are: each non-trivial virtual of A against the most similar
virtual of the same class in B (BSim cosine from bsim_match.py). Slot numbers are not compared:
they move when a base class gains virtuals (CObject: 22 in Aozora, 50 in マジこい！). Programs in
the bsim folder are found by the exes' file names.

RTTI (x86): a TypeDescriptor holds ".?AVName@@" at +8; a CompleteObjectLocator is {0, offset,
cdOffset, TypeDescriptor*, ...}; vftable[-1] points at its COL (offset 0 = the primary vftable).
"""
import collections, os, re, struct, sys

import pefile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bsim_match


def vtables(path):
    """{class name: [function addresses of its primary vftable]}"""
    pe = pefile.PE(path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    code = [(base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize) for s in pe.sections
            if s.Characteristics & 0x20000000]

    def in_code(v):
        return any(a <= v < b for a, b in code)

    tds = {base + m.start() - 8: m.group(1).decode()
           for m in re.finditer(rb'\.\?AV([A-Za-z0-9_]+)@@\x00', img)}
    cols = {}
    for o in range(0, len(img) - 16, 4):
        sig, off, _, td = struct.unpack_from('<IIII', img, o)
        if sig == 0 and off == 0 and td in tds:
            cols[base + o] = tds[td]
    out = {}
    for o in range(0, len(img) - 8, 4):
        p = struct.unpack_from('<I', img, o)[0]
        if p in cols and cols[p] not in out:
            slots = []
            at = o + 4
            while at + 4 <= len(img) and len(slots) < 400:
                f = struct.unpack_from('<I', img, at)[0]
                if not in_code(f):
                    break
                slots.append(f)
                at += 4
            if slots:
                out[cols[p]] = slots
    return out


def main(argv):
    if len(argv) != 4:
        sys.exit(__doc__)
    folder, exe_a, exe_b = argv[1:]
    va, vb = vtables(exe_a), vtables(exe_b)
    shared = sorted(set(va) & set(vb))
    print(f'{os.path.basename(exe_a)}: {len(va)} classes with a vftable, {os.path.basename(exe_b)}: {len(vb)}, '
          f'same name: {len(shared)}')
    progs = bsim_match.load_folder(folder)
    pa = bsim_match.find_program(progs, os.path.basename(exe_a))
    pb = bsim_match.find_program(progs, os.path.basename(exe_b))
    fa, fb = progs[pa], progs[pb]
    vectors = bsim_match.Vectors(progs)

    def nontrivial(fns, addrs):
        return sorted({a for a in addrs if fns.get(a, {}).get('insns', 0) >= 8 and fns[a]['features']})

    buckets = collections.Counter()
    per_class = []
    for c in shared:
        own_a, own_b = nontrivial(fa, va[c]), nontrivial(fb, vb[c])
        if not own_b:
            continue
        scores = [max(bsim_match.cosine(vectors.of(fa[a]), vectors.of(fb[b])) for b in own_b) for a in own_a]
        for s in scores:
            buckets['>=0.8' if s >= 0.8 else '0.5-0.8' if s >= 0.5 else '<0.5'] += 1
        if scores:
            per_class.append((sum(scores) / len(scores), c, len(va[c]), len(vb[c]), len(scores)))
    total = sum(buckets.values())
    print(f'non-trivial virtuals of {pa} compared (best within the same class in {pb}): {total}')
    for k in ['>=0.8', '0.5-0.8', '<0.5']:
        print(f'  {k:8s} {buckets[k]:4d}  {100 * buckets[k] / max(1, total):5.1f}%')
    print('classes by mean similarity (vftable slots A / B, virtuals compared):')
    for m, c, na, nb, k in sorted(per_class, reverse=True):
        print(f'  {c:24s} {m:4.2f}  ({na} / {nb}, {k})')
    only_a, only_b = sorted(set(va) - set(vb)), sorted(set(vb) - set(va))
    print(f'only in {os.path.basename(exe_a)} ({len(only_a)}): {", ".join(only_a)}')
    print(f'only in {os.path.basename(exe_b)} ({len(only_b)}): {", ".join(only_b)}')


if __name__ == '__main__':
    main(sys.argv)
