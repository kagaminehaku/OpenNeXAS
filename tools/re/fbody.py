"""fbody.py <organized dir> <addr hex>...: function bodies by address."""
import sys, re, os, glob
sys.stdout.reconfigure(encoding='utf-8')
root = sys.argv[1]
want = [int(x, 16) for x in sys.argv[2:]]
for f in glob.glob(os.path.join(root, '**', '*.c'), recursive=True):
    txt = open(f, encoding='utf-8', errors='replace').read()
    for m in re.finditer(r'// 0x([0-9a-f]{8}) \|[^\n]*\n(?://[^\n]*\n)*', txt):
        a = int(m.group(1), 16)
        if a in want:
            end = txt.find('\n// ====', m.end())
            print(f'##### 0x{a:x} ({os.path.basename(f)})')
            print(re.sub(r'\n\s*\n', '\n', txt[m.end():end if end > 0 else None])[:3000])
