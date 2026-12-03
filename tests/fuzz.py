#!/usr/bin/env python3
"""Random well-typed programs over ints, vectors and maps; babashka is the oracle."""
import random, subprocess, sys, tempfile, os
seed=int(sys.argv[1]) if len(sys.argv)>1 else 1; N=int(sys.argv[2]) if len(sys.argv)>2 else 400
R=random.Random(seed); root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
cnt=0
def fresh(p):
    global cnt; cnt+=1; return f"{p}{cnt}"
def pick(env,t): return [n for n,k in env if k==t]
def e(t,env,d):
    vs=pick(env,t)
    if vs and (d<=0 or R.random()<.3): return R.choice(vs)
    if d<=0: return {'i':str(R.randint(0,9)),'v':'[%d %d]'%(R.randint(0,9),R.randint(0,9)),'m':'{0 [%d] 1 [%d]}'%(R.randint(0,9),R.randint(0,9))}[t]
    g=lambda t,env=env:e(t,env,d-1); c=R.randrange(9)
    if c==0:
        n=fresh('x');k=R.choice('ivm');return f"(let [{n} {g(k)}] {e(t,env+[(n,k)],d-1)})"
    if c==1: return f"(if (< {g('i')} {g('i')}) {g(t)} {g(t)})"
    if c==2:
        i,a=fresh('i'),fresh('a');k=R.choice('iv')
        en=env+[(a,t)]
        b=fresh('b'); en2=en+[(b,k)]
        return f"((fn again [{i} {a} {b}] (if (< {i} {R.randint(1,4)}) (again (+ {i} 1) {e(t,en2+[(i,'i')],d-2)} {e(k,en2+[(i,'i')],d-2)}) {e(t,en2,d-2)})) 0 {g(t)} {g(k)})"
    if c==3:
        p=fresh('p');k=R.choice('ivm');return f"((fn [{p}] {e(t,env+[(p,k)],d-1)}) {g(k)})"
    if c==4:
        f,p=fresh('f'),fresh('p');k=R.choice('ivm')
        b=e(t,env+[(p,k)],d-2); body=f"(+ ({f} {g(k)}) ({f} {g(k)}))" if t=='i' else f"(let [z{f} ({f} {g(k)}) y{f} ({f} {g(k)})] {R.choice(['z','y'])}{f})"
        return f"(let [{f} (fn [{p}] {b})] {body})"
    if t=='i': return R.choice([lambda:f"(+ {g('i')} {g('i')})",lambda:f"(- {g('i')} {g('i')})",lambda:f"(count {g('v')})",lambda:f"(nth {g('v')} 0)",lambda:f"(peek {g('v')})",lambda:f"(do {g('v')} {g('i')})",lambda:f"(count (get {g('m')} 0))"])()
    if t=='v': return R.choice([lambda:f"(conj {g('v')} {g('i')})",lambda:f"(assoc {g('v')} 0 {g('i')})",lambda:f"[{g('i')} {g('i')} {g('i')}]",lambda:f"(get {g('m')} 1)",lambda:f"(conj (pop {g('v')}) {g('i')})",lambda:f"[(peek {g('v')}) (count (conj {g('v')} 1))]",lambda:f"(update {g('v')} 0 + {g('i')})"])()
    return R.choice([lambda:f"(assoc {g('m')} {R.randint(0,3)} {g('v')})",lambda:f"(update {g('m')} {R.randint(0,1)} conj {g('i')})",lambda:f"(assoc {g('m')} 1 (conj (get {g('m')} 0) {g('i')}))",lambda:"{0 %s 1 %s}"%(g('v'),g('v'))])()
def show(x): return f"(let [m {x}] (println (count m) (get m 0) (get m 1) (get m 2) (get m 3)))"
progs=[]
for i in range(N):
    p=e('m',[],R.randint(2,7))
    if len(p)<6000: progs.append(show(p))
with tempfile.TemporaryDirectory() as d:
    f=d+'/p.clj'; open(f,'w').write('\n'.join(progs)+'\n')
    open(f+'.lun','w').write(('\n'.join(progs)+'\n').replace('(println ','(println io '))
    want=subprocess.run(['bb',f],capture_output=True,text=True)
    assert want.returncode==0,want.stderr[:500]
    for b in sys.argv[3:] or ['lunula','lunula-asan']:
        got=subprocess.run([root+"/"+b,'-'],stdin=open(f+'.lun'),capture_output=True,text=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
        w,o=want.stdout.replace('nil','').split('\n'),got.stdout.replace('nil','').split('\n')
        if got.returncode or w!=o:
            for i,(x,y) in enumerate(zip(w,o)):
                if x!=y: print(b,'seed',seed,'MISMATCH\n',progs[i],'\nwant',x,'\ngot ',y); break
            print(b,'seed',seed,'exit',got.returncode,len(o),'of',len(w),(got.stdout[-100:] if got.returncode else ''),got.stderr[:900]); 
            if got.returncode: print(progs[min(len(o)-1,len(progs)-1)][:1500])
            sys.exit(1)
# leak balance: live objects must not grow when each program runs again (globals hold only ints)
src='(defn chk [f] (f) (let [a (%live)] (do (f) (f) (f) (- (%live) a))))\n'
for i,p in enumerate(progs): src+=f"(let [n (chk (fn [] {p.replace('(println','(list')}))] (if (= n 0) nil (println io 'LEAK {i} n)))\n"
src=src.replace("'LEAK",'"LEAK"')
with tempfile.TemporaryDirectory() as d:
    f=d+'/l.lun'; open(f,'w').write(src); got=subprocess.run([root+'/lunula','-'],stdin=open(f),capture_output=True,text=True)
    if got.stdout or got.returncode:
        print('seed',seed,got.stdout[:300],got.stderr[:300]); 
        if 'LEAK' in got.stdout: print(progs[int(got.stdout.split()[1])][:1500])
        sys.exit(1)
print('fuzz seed',seed,len(progs),'programs ok')
