"""plcase.py <gen.cpp> aozora|parfait <id hex>...: the player's code for each case."""
import sys, re
sys.stdout.reconfigure(encoding='utf-8')
L = open(sys.argv[1], encoding='utf-8').read()
cut = L.index('bool ScriptVm::call_builtin_parfait')
part = L[:cut] if sys.argv[2] == 'aozora' else L[cut:]
lines = part.splitlines()
for want in [int(x, 16) for x in sys.argv[3:]]:
    for i, l in enumerate(lines):
        if re.search(r'\bcase 0x%03x:' % want, l):
            out = [l]
            depth = 0
            for l2 in lines[i + 1:i + 60]:
                if re.match(r'\s*case 0x[0-9a-f]+:', l2) and depth <= 0 and not l2.strip().startswith('case 0x%03x' % want):
                    # stop at the next case at this level unless we are inside a block
                    if out[-1].strip().endswith(('break;', 'return true;', '}', 'return false;')) or 'return' in out[-1]:
                        break
                out.append(l2)
                depth += l2.count('{') - l2.count('}')
            print(f'##### 0x{want:03x}'); print('\n'.join(out)); break
    else:
        print(f'##### 0x{want:03x}: no case')
