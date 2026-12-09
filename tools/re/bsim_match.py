"""bsim_match.py <bsim folder> <base program> [--ref <ref code dir>] [--list <program> <file.tsv>]:
how many functions of each other program have a counterpart in the base program, from the BSim
feature hashes bsim_export.ps1 wrote (<program>.jsonl per program).

Each function is a TF-IDF weighted vector of its BSim features (idf over every program in the
folder); similarity = cosine; a pair is "mutual" when each is the other's best match. Functions
under 12 instructions are left out (stubs match anything). With --ref (a folder holding
organized/, the Majikoi decompile split by module) the base's functions are grouped by module
and library code (99_third_party) is told apart. --list writes every function of a program with
its best base match and score (a start for carrying names over).
"""
import collections, json, math, os, re, sys

MIN_INSNS = 12


def load_folder(folder):
    """{program name: {entry address: function dict}} from <folder>/*.jsonl."""
    progs = {}
    for f in sorted(os.listdir(folder)):
        if not f.endswith('.jsonl'):
            continue
        fns = {}
        for line in open(os.path.join(folder, f), encoding='utf-8'):
            j = json.loads(line)
            j['addr'] = int(j['entry'], 16)
            fns[j['addr']] = j
        progs[f[:-6]] = fns
    return progs


def find_program(progs, name):
    """The program whose name is `name` or starts with it, case ignored."""
    low = name.lower()
    for n in progs:
        if n.lower() == low:
            return n
    hits = [n for n in progs if n.lower().startswith(low)]
    if len(hits) != 1:
        sys.exit(f'program {name!r}: {"no match" if not hits else "ambiguous " + str(hits)} in {sorted(progs)}')
    return hits[0]


class Vectors:
    """TF-IDF vectors of the BSim features, idf over every function of every program."""

    def __init__(self, progs):
        self.df = collections.Counter()
        self.n = 0
        for fns in progs.values():
            for fn in fns.values():
                self.n += 1
                self.df.update(set(fn['features']))
        self.cache = {}

    def of(self, fn):
        key = id(fn)
        if key not in self.cache:
            tf = collections.Counter(fn['features'])
            v = {h: (1 + math.log(c)) * math.log(self.n / self.df[h]) for h, c in tf.items()}
            norm = math.sqrt(sum(x * x for x in v.values())) or 1
            self.cache[key] = {h: x / norm for h, x in v.items()}
        return self.cache[key]


def cosine(a, b):
    if len(a) > len(b):
        a, b = b, a
    return sum(w * b.get(h, 0) for h, w in a.items())


def big(fn):
    return fn['insns'] >= MIN_INSNS and fn['features']


class Index:
    """Inverted index of one program's vectors: best matches of a vector by accumulated dot products."""

    def __init__(self, fns, vectors):
        self.inv = collections.defaultdict(list)
        self.vec = {}
        for a, fn in fns.items():
            if big(fn):
                v = vectors.of(fn)
                self.vec[a] = v
                for h, x in v.items():
                    self.inv[h].append((a, x))

    def best(self, v, k=1):
        score = collections.defaultdict(float)
        for h, x in v.items():
            for a, y in self.inv.get(h, ()):
                score[a] += x * y
        return sorted(score.items(), key=lambda t: -t[1])[:k]


def match(base_fns, other_fns, vectors):
    """[(other addr, base addr or None, score, mutual)] for every non-stub function of `other`."""
    bi, oi = Index(base_fns, vectors), Index(other_fns, vectors)
    rows = []
    for a, v in oi.vec.items():
        b = bi.best(v)
        if not b:
            rows.append((a, None, 0.0, False))
            continue
        ba, s = b[0]
        back = oi.best(bi.vec[ba])
        rows.append((a, ba, s, bool(back) and back[0][0] == a))
    return rows


def modules(ref):
    """{address: (module folder, function name)} from ref/organized/**.c headers."""
    out = {}
    for root, _, files in os.walk(os.path.join(ref, 'organized')):
        for f in files:
            if f.endswith('.c'):
                d = os.path.basename(root)
                for line in open(os.path.join(root, f), encoding='utf-8', errors='replace'):
                    m = re.match(r'^// 0x00([0-9a-fA-F]{6}) \| (\S+)', line)
                    if m:
                        out[int(m.group(1), 16)] = (d, m.group(2))
    return out


def bucket(s):
    return '>=0.9' if s >= 0.9 else '0.8-0.9' if s >= 0.8 else '0.7-0.8' if s >= 0.7 else '0.5-0.7' if s >= 0.5 else '<0.5'


def main(argv):
    args = list(argv[1:])
    ref = lst = None
    if '--ref' in args:
        i = args.index('--ref')
        ref = args[i + 1]
        del args[i:i + 2]
    if '--list' in args:
        i = args.index('--list')
        lst = (args[i + 1], args[i + 2])
        del args[i:i + 3]
    if len(args) != 2:
        sys.exit(__doc__)
    progs = load_folder(args[0])
    base = find_program(progs, args[1])
    vectors = Vectors(progs)
    mod = modules(ref) if ref else {}
    third_party = lambda a: mod.get(a, ('',))[0] == '99_third_party'
    base_big = [a for a, fn in progs[base].items() if big(fn)]
    for name, fns in progs.items():
        if name == base:
            continue
        rows = match(progs[base], fns, vectors)
        engine = [r for r in rows if r[1] is None or r[2] < 0.5 or not third_party(r[1])]
        lib = len(rows) - len(engine)
        print(f'\n== {name}: {len(fns)} functions, {len(rows)} with >= {MIN_INSNS} instructions'
              + (f'; {lib} match {base} library code at >= 0.5' if mod else '') + f'; {len(engine)} compared')
        b = collections.Counter(bucket(r[2]) for r in engine)
        mb = collections.Counter(bucket(r[2]) for r in engine if r[3])
        for k in ['>=0.9', '0.8-0.9', '0.7-0.8', '0.5-0.7', '<0.5']:
            print(f'  {k:8s} {b[k]:5d} {100 * b[k] / max(1, len(engine)):5.1f}%   mutual best: {mb[k]:5d}')
        if mod:
            matched = {r[1] for r in engine if r[2] >= 0.8 and r[3]}
            per = collections.Counter(mod.get(a, ('unnamed',))[0] for a in base_big)
            hit = collections.Counter(mod.get(a, ('unnamed',))[0] for a in matched)
            print(f'  {base} functions with a confident counterpart (>= 0.8, mutual), by module:')
            for m in sorted(per):
                if m != '99_third_party':
                    print(f'    {m:26s} {hit[m]:4d} / {per[m]:4d}  {100 * hit[m] / per[m]:5.1f}%')
        if lst and find_program(progs, lst[0]) == name:
            with open(lst[1], 'w', encoding='utf-8') as out:
                out.write(f'{name}\tname\tinsns\t{base}\tbase name\tscore\tmutual\tmodule\n')
                for a, ba, s, mutual in sorted(rows):
                    bn = progs[base][ba]['name'] if ba is not None else ''
                    m = mod.get(ba, ('', ''))
                    out.write(f'{a:08x}\t{fns[a]["name"]}\t{fns[a]["insns"]}\t'
                              f'{"" if ba is None else f"{ba:08x}"}\t{m[1] or bn}\t{s:.3f}\t{int(mutual)}\t{m[0]}\n')
            print(f'  list: {lst[1]}')


if __name__ == '__main__':
    main(sys.argv)
