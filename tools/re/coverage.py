"""Which functions of an organized decompile (ref code/organized*/) the player already cites.

usage: python tools/re/coverage.py [organized_dir] [out_dir]

For every function header "// 0x00XXXXXX | Name  (original: FUN_...)" in the module files (not
99_third_party), finds the addresses cited anywhere in src/ and docs/ (0x4xxxxx / 0x5xxxxx) and
counts those that fall inside the function (from its start to the next function's start). Writes
one TSV per module: address, name, lines, cites, where (first few citing files). A function with
0 cites has never been looked at by the player's code or notes.
"""
import os, re, sys, bisect, collections

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
org = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "ref code", "organized")
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(org, "_coverage")
os.makedirs(out, exist_ok=True)

head = re.compile(r"^// 0x([0-9a-fA-F]{8}) \| (\S+)")
funcs = []  # (start, name, module, lines)
for d in sorted(os.listdir(org)):
    p = os.path.join(org, d)
    if not os.path.isdir(p) or d.startswith("99_") or d.startswith("_") or d == "include":
        continue
    for f in sorted(os.listdir(p)):
        if not f.endswith(".c"):
            continue
        mod = f"{d}/{f}"
        cur = None
        with open(os.path.join(p, f), encoding="utf-8", errors="replace") as fh:
            for line in fh:
                m = head.match(line)
                if m:
                    if cur:
                        funcs.append(cur)
                    cur = [int(m.group(1), 16), m.group(2), mod, 0]
                elif cur:
                    cur[3] += 1
        if cur:
            funcs.append(cur)
funcs.sort()
starts = [f[0] for f in funcs]

cite = re.compile(r"0x(?:00)?([45][0-9a-fA-F]{5})\b")
hits = collections.defaultdict(collections.Counter)
for base in ("src", "docs", "tools"):
    for dp, _, fs in os.walk(os.path.join(root, base)):
        if any(x in dp for x in ("bin", "obj", "node_modules")):
            continue
        for f in fs:
            if not f.endswith((".cpp", ".h", ".cs", ".md", ".tsv", ".py")) or f == "coverage.py":
                continue
            path = os.path.join(dp, f)
            rel = os.path.relpath(path, root).replace("\\", "/")
            try:
                text = open(path, encoding="utf-8", errors="replace").read()
            except OSError:
                continue
            for m in cite.finditer(text):
                a = int(m.group(1), 16)
                i = bisect.bisect_right(starts, a) - 1
                if i >= 0:
                    hits[i][rel] += 1

by_mod = collections.defaultdict(list)
for i, (a, name, mod, lines) in enumerate(funcs):
    c = hits.get(i, collections.Counter())
    where = ",".join(f for f, _ in c.most_common(3))
    by_mod[mod].append((a, name, lines, sum(c.values()), where))

summary = []
for mod, rows in by_mod.items():
    fn = os.path.join(out, mod.replace("/", "__").replace(".c", ".tsv"))
    with open(fn, "w", encoding="utf-8") as fh:
        fh.write("addr\tname\tlines\tcites\twhere\n")
        for a, name, lines, n, where in rows:
            fh.write(f"0x{a:06x}\t{name}\t{lines}\t{n}\t{where}\n")
    cited = sum(1 for r in rows if r[3])
    lines_all = sum(r[2] for r in rows)
    lines_unc = sum(r[2] for r in rows if not r[3])
    summary.append((mod, len(rows), cited, lines_all, lines_unc))
with open(os.path.join(out, "_summary.tsv"), "w", encoding="utf-8") as fh:
    fh.write("module\tfunctions\tcited\tlines\tuncited_lines\n")
    for s in summary:
        fh.write("\t".join(map(str, s)) + "\n")
for s in summary:
    print(f"{s[0]:55} {s[2]:4}/{s[1]:<4} cited   {s[4]:6}/{s[3]:<6} lines uncited")
