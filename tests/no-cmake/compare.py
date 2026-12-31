# cmp.py <source root> <cmake build> <pure project root>: what the two builds compile, compared.
import json,sys,os,shlex,re,collections
root,ref,pure=[os.path.realpath(x) for x in sys.argv[1:4]]
def load(cc,root,drop=()):
    out=collections.defaultdict(lambda:[set(),set(),set(),0])
    for e in json.load(open(cc)):
        f=os.path.realpath(os.path.join(e['directory'],e['file']))
        a=shlex.split(e['command'],posix=os.name!='nt'); a=[x.replace('/D','-D',1) if x[:2]=='/D' else x.replace('/I','-I',1) if x[:2]=='/I' else x for x in a]
        inside=f.startswith(root+os.sep) and '.mud' not in f and not f.startswith(ref)
        key=os.path.relpath(f,root).replace(os.sep,'/') if inside else 'gen:'+os.path.basename(f)
        if '_deps' in f or 'mud-no-window' in f: continue
        r=out[key]; r[3]+=1; i=1; r[2].add('compiled as '+('C++' if re.search(r'\+\+|-TP|/TP|cl\.exe',a[0]+' '+' '.join(a[:2])) and '-std=c' not in ' '.join(x for x in a if x.startswith('-std=c') and '++' not in x) else 'C'))
        while i<len(a):
            t=a[i]
            if t in('-I','-isystem','-iquote','-D','-include','-o','-c','-arch','-isysroot','-MF','-MT','-x','-Xclang'):
                v=a[i+1] if i+1<len(a) else ''
                if t=='-D': r[0].add(v)
                if t in('-I','-isystem'): r[1].add(norm(v,root))
                i+=2; continue
            if t.startswith('-D'): r[0].add(t[2:])
            elif t.startswith('-I'): r[1].add(norm(t[2:],root))
            elif t.startswith('-') and not re.match(r'-(W|M|g|O|c$|o)',t): r[2].add(t)
            i+=1
    return out
def norm(v,root):
    v=os.path.realpath(v.strip('"'))
    return os.path.relpath(v,root) if v.startswith(root+os.sep) and '.mud' not in v and not v.startswith(ref) else ('<build>' if v.startswith(ref) or '.mud' in v else '<library>')
A=load(ref+'/compile_commands.json',root); B=load(pure+'/compile_commands.json',pure)
print(f'files: cmake {len(A)}, pure {len(B)}')
print('only cmake:',*sorted(set(A)-set(B))); print('only pure:',*sorted(set(B)-set(A)))
for k,n in ((0,'defines'),(1,'include folders'),(2,'other flags')):
    d=collections.Counter()
    for f in set(A)&set(B):
        for x in A[f][k]-B[f][k]: d['cmake only '+x]+=1
        for x in B[f][k]-A[f][k]: d['pure only '+x]+=1
    print(n+':', '; '.join(f'{k} ({v})' for k,v in d.most_common(14)) or 'same')
