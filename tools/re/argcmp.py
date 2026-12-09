import sys,re
sys.stdout.reconfigure(encoding='utf-8')
disp,gen,use,which=sys.argv[1:5]
src=open(disp,encoding='utf-8',errors='replace').read()
body=src[src.index('switch(param_2)'):]
cases=re.split(r'\n  case ',body)[1:]
exe={}
for c in cases:
    head,rest=c.split(':',1)
    head=head.strip()
    try: k=int(head,16) if head.startswith('0x') else int(head)
    except: continue
    idx=[int(x,16) if x.startswith('0x') else int(x) for x in re.findall(r'param_3\[(0x[0-9a-f]+|\d+)\]',rest)]
    if '*param_3' in rest: idx.append(0)
    first=rest.strip().splitlines()[0].strip()[:80] if rest.strip() else ''
    exe[k]=(max(idx)+1 if idx else 0, first)
L=open(gen,encoding='utf-8').read()
part=L[:L.index('bool ScriptVm::call_builtin_parfait')] if which=='aozora' else L[L.index('bool ScriptVm::call_builtin_parfait'):]
pl={}
blocks=re.split(r'\n\s*case (0x[0-9a-f]+):',part)
ids=[];i=1
while i<len(blocks):
    k=int(blocks[i],16); b=blocks[i+1]
    ids.append(k)
    first=b.split('\n')[0]
    if b.strip()=='' or (first.strip()=='' and re.match(r'\s*case',b.split('\n')[1] if len(b.split('\n'))>1 else '')):
        i+=2; continue
    m=[int(x) for x in re.findall(r'\b[IS]\((\d+)\)',b)]
    for kk in ids: pl[kk]=max(m)+1 if m else 0
    ids=[]; i+=2
uses={int(a,16):int(b[1:]) for a,b in re.findall(r'(0x[0-9a-f]+) (x\d+)',open(use,encoding='utf-8',errors='replace').read())}
print('id    uses  exe  plyr  exe_call')
for k in sorted(uses,key=lambda k:-uses[k]):
    e=exe.get(k,(None,'NOT IN EXE SWITCH'))
    p=pl.get(k)
    flag=''
    if p is None: flag=' <-- no case'
    elif e[0] is not None and p>e[0]: flag=' <-- reads more than exe'
    elif e[0] is not None and p<e[0]: flag=' (reads fewer)'
    print(f'0x{k:03x} {uses[k]:6} {str(e[0]):>4} {str(p):>4}  {e[1]}{flag}')
