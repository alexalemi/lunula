#!/usr/bin/env python3
"""Many live versions of big vectors and maps, written in random order; a Python model is the oracle.
Vector items are runs of ints and runs of vectors, so the block scans of counts and frees see both kinds of block.
Exercises overlays: shared writes, dropped bases (fold-in), credits (re-flattening), pop then push; and a read of a
key followed by a write of it or of another key."""
import random,subprocess,sys,os
R=random.Random(int(sys.argv[1]) if len(sys.argv)>1 else 1);root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src=['(def fails 0)','(defn chk [name a b] (if (= a b) nil (do (*println* "BAD" name) (raise :bad))))',
'(defn step [vs o] (let [[k src dst a c] o b (if (= 0 (mod c 3)) c [c]) x (nth vs src) y (if (= k 0) (assoc x a b) (if (= k 1) (conj x b) (if (= k 2) (if (< 0 (count x)) (pop x) x) (if (= k 3) (dissoc x a) (if (= k 4) (update x a conj b) (if (= k 5) (do (pr-str x) (assoc x a b)) (if (= k 7) (into (slice x 0 a) (slice x a (count x))) (if (= k 6) ((fn again [i x] (if (< i 300) (again (+ i 1) (assoc x (mod (* i 7) a) [i])) x)) 0 x) (if (= k 8) (let [g (get x a 0)] (assoc x (if (= 0 (mod c 2)) a c) (if (= g 0) b g))) x)))))))))] (assoc vs dst y)))',
'(defn apply-ops [vs ops] ((fn again [i vs] (if (< i (count ops)) (again (+ i 1) (step vs (nth ops i))) vs)) 0 vs))']
for t in range(30):
    isv=t%2==0; n=R.choice([60,70,200,1000]); W=R.choice([2,4,8])
    val=lambda b:b if b%3==0 else [b]
    base=[(i if i%200<130 else [i]) for i in range(n)] if isv else {i:i for i in range(n)}
    vs=[base.copy() for _ in range(W)]; ops=[]
    for _ in range(300):
        s,d=R.randrange(W),R.randrange(W); x=vs[s]; c=x.copy()
        k=R.choice([0,0,0,1,1,2,2,2,2,5,6,7] if isv else [0,0,0,3,3,3,5,6,8,8,8]); b=R.randrange(1000)
        if isv:
            if k in(0,5) and not x: continue
            a=R.randrange(len(x)) if x else 0
            if k in(0,5): c[a]=val(b)
            elif k==1: c.append(val(b))
            elif k==2:
                if c: c.pop()
            elif k==7: pass
            else:
                a=min(len(x),150)
                if a==0: continue
                for i in range(300): c[i*7%a]=[i]
        else:
            a=R.randrange(n*2)
            if k in(0,5): c[a]=val(b)
            elif k==3: c.pop(a,None)
            elif k==8: # read a, then write a or another key: the put looks first at the entry the get found, in a map that may be shared
                g=c.get(a,0); c[a if b%2==0 else b]=val(b) if g==0 else g
            else:
                a=150
                for i in range(300): c[i*7%a]=[i]
        vs[d]=c; ops.append(f'[{k} {s} {d} {a} {b}]')
    mk=f'(map (fn [i] (if (< (mod i 200) 130) i [i])) (range {n}))' if isv else f'(reduce (fn [m i] (assoc m i i)) {{}} (range {n}))'
    src.append(f'(defn go{t} [ops] (apply-ops (let [b {mk}] [{" ".join("b" for _ in range(W))}]) ops))')
    src.append(f'(def ops{t} (quote [{" ".join(ops)}]))')
    src.append(f'(let [x (go{t} ops{t}) l0 (%live)] (do (go{t} ops{t}) (if (< (- (%live) l0) 20) nil (do (*println* "LEAK {t}" (- (%live) l0)) (def fails 1)))))')
    src.append(f'(def r (go{t} ops{t}))')
    for i,m in enumerate(vs):
        if isv: src.append(f'(def w [])'); lit=[str(x) for x in m]; src+= [f'(def w (into w (quote [{" ".join(lit[j:j+150])}])))' for j in range(0,len(lit),150)]
        else: src.append('(def w {})'); items=list(m.items()); src+=[f'(def w (into w (quote [{" ".join(f"[{a} {b}]" for a,b in items[j:j+100])}])))' for j in range(0,len(items),100)]
        src.append(f'(chk "t{t} v{i}" (nth r {i}) w) (chk "count" (count (nth r {i})) {len(m)}) (chk "print" (pr-str (nth r {i})) (pr-str w))')
        ks=[R.randrange(max(1,len(m))) for _ in range(5)]
        src.append(' '.join(f'(chk "get" (get (nth r {i}) {k}) (get w {k}))' for k in ks))
src.append('(if (= fails 0) (*println* "ok" (%shares)) (raise "failures"))')
f=os.environ.get('TMPDIR','/tmp')+f'/lunula-ver-{os.getpid()}.lun';open(f,'w').write('\n'.join(src))
for b in ['lunula','lunula-asan']:
    g=subprocess.run([root+'/'+b,'-'],stdin=open(f),capture_output=True,text=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
    if g.returncode: print(b,'FAILED',g.returncode,g.stdout[:400],g.stderr[:1500],f);sys.exit(1)
os.remove(f);print('versions',g.stdout.strip())
