#!/usr/bin/env python3
"""Random pipelines with shadowed names, destructuring, captured locals and effects; babashka (eager versions) is the oracle."""
import random,subprocess,sys,os,tempfile
seed=int(sys.argv[1]) if len(sys.argv)>1 else 1;N=int(sys.argv[2]) if len(sys.argv)>2 else 400
R=random.Random(seed);root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)));n=0
NAMES=['x','y','acc','f','coll','v','n','i','conj','count','nth','reduce','map','a','b','p','to','from','entries','odd?','inc']
CALLED={'conj','count','nth','reduce','map','odd?','inc','entries'}
def I(env,d):
    ints=[k for k,t in env.items() if t=='i']
    if d<=0 or R.random()<.25:return R.choice(ints) if ints and R.random()<.7 else str(R.randint(0,9))
    c=R.randrange(14);g=lambda:I(env,d-1);free=lambda f:f not in env
    def F(k=1):
        xs=R.sample(NAMES,k);return f"(fn [{' '.join(xs)}] {I({**env,**{x:'i' for x in xs}},d-1)})"
    if c==8:return f"(ap1 {F()} {g()})"
    if c==9:return f"(twice2 {F() if R.random()<.8 or not free('inc') else 'inc'} {g()})"
    if c==10:return f"(fold2 {F(2)} {W(env,d-1)})"
    if c==11:return R.choice([f"((mk {F()} {g()}) {g()})",f"((compose {F()} {F()}) {g()})"])
    if c==12:return f"(late {F()} {g()} {g()})"
    if c==13:return f"(shadow {F()} {g()})"
    if c==0:return f"(+ {g()} {g()})"
    if c==1:return f"(- {g()} {g()})"
    if c==2 and free('reduce'):x,y=R.sample(NAMES,2);return f"(reduce (fn [{x} {y}] {I({**env,x:'i',y:'i'},d-1)}) {g()} {W(env,d-1)})"
    if c==3 and free('reduce'):return f"(reduce + {g()} {W(env,d-1)})"
    if c==4 and free('count'):return f"(count {W(env,d-1)})"
    if c==5:return f"(note {g()})"
    if c==6:return f"(if (< {g()} {g()}) {g()} {g()})"
    if c==7:x=R.choice(NAMES);return f"(let [{x} {g()}] {I({**env,x:'i'},d-1)})"
    return g()
USER='''(defn ap1 [f x] (+ (f x) 1)) (defn twice2 [f x] (f (f x))) (defn fold2 [conj acc] (reduce (fn [a b] (conj a b)) 0 acc)) (defn mk [f y] (fn [x] (+ y (f x))))
(defn both [f g x] [(f x) (g x)]) (defn sel [p xs] (filter (fn [x] (p x)) xs)) (defn each2 [f xs] (map (fn [x] (f (f x))) xs)) (defn compose [f g] (fn [x] (f (g x)))) (defn late [g a b] (let [x (+ a b) y (g x)] (- y x)))
(defn shadow [f x] (let [f (f x) g (fn [f] (+ f 1))] (g f)))
'''
def W(env,d):
    vs=[k for k,t in env.items() if t=='v']
    if vs and R.random()<.3:return R.choice(vs)
    if d<=0:return R.choice(['[1 2 3]','(range 4)','[]','[5 8]'])
    c=R.randrange(12);x=R.choice(NAMES);g=lambda:W(env,d-1);free=lambda f:f not in env
    if c==0 and free('map'):return f"(map (fn [{x}] {I({**env,x:'i'},d-1)}) {g()})"
    if c==1:return f"(filter (fn [{x}] (< {I({**env,x:'i'},d-1)} {I({**env,x:'i'},d-2)})) {g()})"
    if c==2:return f"(remove (fn [{x}] (< {I({**env,x:'i'},d-1)} 4)) {g()})"
    if c==3:return f"(into {g()} {g()})"
    if c==4 and free('map') and free('inc'):return f"(map inc {g()})"
    if c==5 and free('odd?'):return f"(filter odd? {g()})"
    if c==6 and free('map'):y=R.choice([q for q in NAMES if q!=x]);return f"(map (fn [[{x} {y}]] {I({**env,x:'i',y:'i'},d-1)}) [[1 2] [3 {I(env,d-1)}]])"
    if c==7:return f"(mapcat (fn [{x}] [{I({**env,x:'i'},d-1)} {I({**env,x:'i'},d-2)}]) {g()})"
    if c==8:return f"(both (fn [{x}] {I({**env,x:'i'},d-1)}) (fn [{x}] {I({**env,x:'i'},d-2)}) {I(env,d-2)})"
    if c==9:return f"(sel (fn [{x}] (< {I({**env,x:'i'},d-2)} 4)) {g()})"
    if c==10:return f"(each2 (fn [{x}] {I({**env,x:'i'},d-2)}) {g()})"
    return f"(let [{x} {g()}] {W({**env,x:'v'},d-1)})"
progs=[]
while len(progs)<N:
    p=W({},R.randint(2,6)) if R.random()<.6 else I({},R.randint(2,6))
    if len(p)<1500:progs.append(p)
clj="(ns t (:refer-clojure :exclude [map filter remove mapcat range])) (defn range [n] (vec (clojure.core/range n))) (def map mapv) (def filter filterv) (defn remove [p c] (filterv (complement p) c)) (defn mapcat [f c] (vec (apply concat (mapv f c))))\n"
pre='(defn note [z] (do (println "note" z) z))\n'+USER;body='\n'.join(f"(println {p})" for p in progs)
env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'}
def strip(s):return s.replace('(','[').replace(')',']').replace('nil','').split('\n')
with tempfile.TemporaryDirectory() as d:
    f=d+'/p.clj';open(f,'w').write(clj+pre+body);w=subprocess.run(['bb',f],capture_output=True,text=True);assert w.returncode==0,w.stderr[:800]
    f=d+'/p.lun';open(f,'w').write((pre+body).replace('(println ','(*println* '))
    fm=d+'/m.lun';ls=body.replace('(println ','(*println* ').split('\n');open(fm,'w').write(pre.replace('(println ','(*println* ')+''.join(f'(defn m{i} []\n'+'\n'.join(ls[i:i+50])+')\n' for i in range(0,len(ls),50))+'(defn main [] (do '+' '.join(f'(m{i})' for i in range(0,len(ls),50))+'))\n') # inside a function: there calls of the program's functions get their bodies (LN_NOINLINE: none does)
    for b in sys.argv[3:] or ['lunula','lunula-asan','lunula -O','lunula-asan -O','lunula main','lunula-asan main','lunula noinline','lunula noinline2','lunula-asan noinline2']:
        b,fx,ev=(b.split()[0],fm,env) if b.endswith(' main') else (b.split()[0],fm,{**env,'LN_NOINLINE':'1'}) if b.endswith(' noinline') else (b.split()[0],fm,{**env,'LN_NOINLINE':'2'}) if b.endswith(' noinline2') else (b,f,env) # noinline2: nothing is copied at all, a built-in's body included
        g=subprocess.run([root+'/'+b.split()[0]]+b.split()[1:]+[fx if fx==fm else '-'],stdin=open(fx),capture_output=True,text=True,env=ev);x,y=strip(w.stdout),strip(g.stdout)
        if x!=y or g.returncode:
            k=0;c=0
            for k,(p,q) in enumerate(zip(x,y)):
                if p!=q:break
            done=sum(1 for l in x[:k] if not l.startswith('note'))
            print(b,'seed',seed,'MISMATCH',progs[min(done,N-1)],'\nwant',x[k:k+3],'\ngot ',y[k:k+3],g.stderr[:600]);sys.exit(1)
print('inline seed',seed,N,'programs ok')
