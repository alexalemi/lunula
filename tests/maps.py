#!/usr/bin/env python3
"""Maps past 16 entries: interleaved assoc/dissoc against a Python dict, and order must depend only on contents. A get
followed by an assoc of the same key or of another (the put looks first at the entry the last get found), with ints,
strings, keywords and small vectors as keys."""
import random,subprocess,sys,os
R=random.Random(int(sys.argv[1]) if len(sys.argv)>1 else 1); root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src=['(defn run-ops [ops m] (reduce (fn [m o] (let [c (count o)] (if (= 2 c) (assoc m (nth o 0) (nth o 1)) (if (= 1 c) (dissoc m (nth o 0)) (let [x (get m (nth o 0) 0)] (if (= 3 c) (assoc m (nth o 1) (+ x (nth o 2))) (assoc (dissoc m (nth o 1)) (nth o 2) (+ x (nth o 3))))))))) m ops))']
want=[]
for t in range(60):
    space=R.choice([20,100,1000,5000]); key=lambda k:(f'[{k%13} {k}]' if t%4==2 else str(k)) if t%3 else (f'"s{k}"' if k%2 else f':k{k}')
    d={};ops=[]
    for _ in range(R.choice([30,300,3000])):
        k=R.randrange(space);c=R.random()
        if c<.25: # read k, then write it or another key with what was read; or read k, remove j, write i
            j=k if R.random()<.6 else R.randrange(space);v=R.randrange(1000);x=d.get(k,0)
            if R.random()<.8: d[j]=x+v; ops.append(f'[{key(k)} {key(j)} {v}]')
            else: i=R.choice([k,j,R.randrange(space)]); d.pop(j,None); d[i]=x+v; ops.append(f'[{key(k)} {key(j)} {key(i)} {v}]')
        elif R.random()<R.choice([.1,.45,.9]): d.pop(k,None); ops.append(f'[{key(k)}]')
        else: v=R.randrange(1000); d[k]=v; ops.append(f'[{key(k)} {v}]')
    chunks=[ops[i:i+100] for i in range(0,len(ops),100)]
    src.append('(def m {})'); src+=[f'(def m (run-ops (quote [{" ".join(c)}]) m))' for c in chunks]
    items=list(d.items()); R.shuffle(items)
    src.append('(def n {})'); src+=[f'(def n (run-ops (quote [{" ".join(f"[{key(k)} {v}]" for k,v in items[i:i+100])}]) n))' for i in range(0,len(items),100)]
    src.append('(*println* (count m) (= m n) (= (pr-str m) (pr-str n)) (= (hash m) (hash n)))'); want.append(f'{len(d)} true true true')
    ks=[R.randrange(space) for _ in range(50)]
    src.append('(*println* '+' '.join(f'(get m {key(k)})' for k in ks)+')'); want.append(' '.join(str(d[k]) if k in d else 'nil' for k in ks))
f=os.environ.get('TMPDIR','/tmp')+f'/lunula-maps-{os.getpid()}.lun'; open(f,'w').write('\n'.join(src))
for b in ['lunula','lunula-asan']:
    g=subprocess.run([root+'/'+b,'-'],stdin=open(f),capture_output=True,text=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
    if g.returncode or g.stdout.strip().split('\n')!=want:
        for i,(x,y) in enumerate(zip(want,g.stdout.split('\n'))):
            if x!=y: print('case',i//2,'want',x[:200],'got',y[:200]);break
        print(b,'FAILED',g.returncode,g.stderr[:600]);sys.exit(1)
os.remove(f);print('maps ok')
