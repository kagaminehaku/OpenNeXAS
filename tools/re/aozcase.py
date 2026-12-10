"""aozcase.py <id hex>...: for each Aozora builtin, the exe dispatcher case (0x420853), the body of the
CMain handler it calls, and the player's case in call_builtin_aozora (script_vm.cpp), one after another."""
import glob, os, re, sys
sys.stdout.reconfigure(encoding='utf-8')
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
ORG = os.path.join(ROOT, 'ref code', 'organized_aozora')
DISP = os.path.join(ORG, '03_script_vm', '02_cmain_builtin_dispatch.c')
VM = os.path.join(ROOT, 'src', 'OpenNeXAS.Core', 'src', 'script_vm.cpp')

funcs = {}
for f in glob.glob(os.path.join(ORG, '**', '*.c'), recursive=True):
    txt = open(f, encoding='utf-8', errors='replace').read()
    for m in re.finditer(r'// 0x([0-9a-f]{8}) \|[^\n]*\n(?://[^\n]*\n)*', txt):
        end = txt.find('\n// ====', m.end())
        funcs[int(m.group(1), 16)] = re.sub(r'\n\s*\n', '\n', txt[m.end():end if end > 0 else None])

d = open(DISP, encoding='utf-8', errors='replace').read()
d = d[d.index('switch(param_2)'):]
heads = [(m.start(), m.group(1)) for m in re.finditer(r'\n  case (0x[0-9a-f]+|\d+):', d)]
vm = open(VM, encoding='utf-8').read()
vm = vm[vm.index('bool ScriptVm::call_builtin_aozora'):vm.index('bool ScriptVm::call_builtin_parfait')].splitlines()

for want in [int(x, 16) for x in sys.argv[1:]]:
    print(f'################ 0x{want:03x}')
    for k, (pos, h) in enumerate(heads):
        if (int(h, 16) if h.startswith('0x') else int(h)) != want:
            continue
        body = d[pos:heads[k + 1][0] if k + 1 < len(heads) else len(d)].strip()
        print('--- exe case'); print(body[:600])
        for a in re.findall(r'_00([0-9a-f]{6})\(', body)[:1]:
            print(f'--- exe 0x{a}'); print(funcs.get(int(a, 16), '(not in organized)')[:2200])
        break
    for i, l in enumerate(vm):
        if re.search(r'\bcase 0x%03x:' % want, l):
            out = [l]
            depth = l.count('{') - l.count('}')
            for l2 in vm[i + 1:i + 50]:
                if depth <= 0 and re.match(r'\s*case 0x[0-9a-f]+:', l2) and out[-1].strip().endswith(('break;', ';', '}')):
                    break
                out.append(l2)
                depth += l2.count('{') - l2.count('}')
            print('--- player'); print('\n'.join(out)); break
    else:
        print('--- player: no case')
