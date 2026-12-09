"""exebody.py <organized dir> <dispatcher file> <id hex>... : the exe handler of each builtin id and its body."""
import sys, re, os, glob
sys.stdout.reconfigure(encoding='utf-8')
root, disp = sys.argv[1], sys.argv[2]
ids = [int(x, 16) for x in sys.argv[3:]]
funcs = {}
for f in glob.glob(os.path.join(root, '**', '*.c'), recursive=True):
    txt = open(f, encoding='utf-8', errors='replace').read()
    for m in re.finditer(r'// 0x([0-9a-f]{8}) \|[^\n]*\n(?://[^\n]*\n)*', txt):
        start = m.end()
        end = txt.find('\n// ====', start)
        funcs[int(m.group(1), 16)] = txt[start:end if end > 0 else None]
src = open(disp, encoding='utf-8', errors='replace').read()
body = src[src.index('switch(param_2)'):]
cases = {}
for c in re.split(r'\n  case ', body)[1:]:
    head, rest = c.split(':', 1)
    head = head.strip()
    try: k = int(head, 16) if head.startswith('0x') else int(head)
    except ValueError: continue
    cases[k] = rest
for k in ids:
    rest = cases.get(k, '')
    print(f'##### builtin 0x{k:03x}: {rest.strip().splitlines()[0].strip() if rest.strip() else "?"}')
    for a in re.findall(r'_00([0-9a-f]{6})\(', rest)[:1]:
        b = funcs.get(int(a, 16), '(not found)')
        b = re.sub(r'\n\s*\n', '\n', b)
        print(b[:2500])
