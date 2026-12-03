#!/usr/bin/env python3
"""Random imperative programs: variables, places, while, loops, & parameters, counters, try. The oracle keeps immutable tuples in Python variables."""
import random,subprocess,sys,os,tempfile
seed=int(sys.argv[1]) if len(sys.argv)>1 else 1;N=int(sys.argv[2]) if len(sys.argv)>2 else 400
R=random.Random(seed);root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)));cnt=0
def fresh(p):
    global cnt;cnt+=1;return f"{p}{cnt}"
class Raise(Exception):pass
class Slow(Exception):pass
steps=0
def tick():
    global steps;steps+=1
    if steps>3000:raise Slow
# every node is (text, eval(env)); env maps names to one-element lists (variables). ints i.., vectors v.., functions f..
def I(E,d):
    vs=[n for n in E if n[0]=='i'];ws=[n for n in E if n[0]=='v'];fs=[n for n in E if n[0]=='f']
    if d<=0 or R.random()<.2:
        if vs and R.random()<.75:n=R.choice(vs);return n,lambda e:e[n][0]
        k=R.randint(0,9);return str(k),lambda e:k
    c=R.randrange(18)
    if c==0:a,b=I(E,d-1),I(E,d-1);return f"(+ {a[0]} {b[0]})",lambda e:a[1](e)+b[1](e)
    if c==1:a,b=I(E,d-1),I(E,d-1);return f"(- {a[0]} {b[0]})",lambda e:a[1](e)-b[1](e)
    if c==2:a,b,x,y=I(E,d-1),I(E,d-1),I(E,d-1),I(E,d-1);return f"(if (< {a[0]} {b[0]}) {x[0]} {y[0]})",lambda e:x[1](e) if a[1](e)<b[1](e) else y[1](e)
    if c==3:return do(E,d,I)
    if c in(4,5) and vs:
        n=R.choice(vs);a=I(E,d-1)
        def f(e):x=a[1](e);e[n][0]=x;return x
        return f"({'mset' if R.random()<.3 else 'set!'} {n} {a[0]})",f
    if c==6 and ws:v=R.choice(ws);k=R.randrange(3);return f"({v} {k})",lambda e:e[v][0][k]
    if c==7 and ws:
        v=R.choice(ws);i,a=I(E,d-2),I(E,d-1)
        def f(e):j=i[1](e)%3;x=a[1](e);t=e[v][0];e[v][0]=t[:j]+(x,)+t[j+1:];return x
        return f"(set! ({v} (mod {i[0]} 3)) {a[0]})",f
    if c==8 and fs:
        n=R.choice(fs);a=I(E,d-1)
        def f(e):
            x=a[1](e);clo=e[n][0];r,new=clo(x);e[n][0]=new;return r
        return f"({n} {a[0]})",f
    if c==9 and vs:
        n=R.choice(vs);p=fresh('i');b=I({**{k:1 for k in E if k[0]!='f'},p:1},d-1)
        def f(e):
            q={k:[x[0]] for k,x in e.items()};q[p]=[e[n][0]];r=b[1](q);e[n][0]=q[p][0];return r
        if sets(b[0])&set(E):return b0(E,d)
        return f"((fn [&{p}] {b[0]}) &{n})",f
    if c==10 and ws:
        v=R.choice(ws);k=R.randrange(3);a=I(E,d-2)
        def f(e):x=a[1](e);t=e[v][0];t=t[:k]+(t[k]+x,)+t[k+1:];e[v][0]=t;return None or x
        return f"(let [z {a[0]}] (do (add! &({v} {k}) z) z))",f
    if c==11:
        E2={k:1 for k in E if k[0]!='f'};a,b,x=I(E2,d-1),I(E2,d-2),I(E2,d-1)
        def f(e):
            try:
                y=a[1](e)
                if y>5:raise Raise
                return b[1](e)
            except Raise:return x[1](e)
        return f"(try (if (> {a[0]} 5) (raise :r) {b[0]}) (catch :r {x[0]}))",f
    if c==12:n=fresh('i');a=I(E,d-1);b=I({**E,n:1},d-1);return f"(let [{n} {a[0]}] {b[0]})",lambda e:(b[1]({**e,n:[a[1](e)]}))
    if c==13:
        i,s=fresh('i'),fresh('i');k=R.randint(1,4);b=I({**E,i:1,s:1},d-1)
        def f(e):
            x,y=0,0
            while x<k:
                tick();q={**e,i:[x],s:[y]};z=b[1](q);x,y=x+1,z
            return y
        if i in sets(b[0]):return b0(E,d)
        return f"(loop [{i} 0 {s} 0] (if (< {i} {k}) (recur (+ {i} 1) {b[0]}) {s}))",f
    if c in(14,15,16) and ws:
        v=R.choice(ws);a,x=fresh('i'),fresh('i');b=I({**{k:1 for k in E if k[0]!='f'},a:1,x:1},d-1);z=I(E,d-2);k=R.randrange(5)
        def f(e):
            q={k:[w[0]] for k,w in e.items()};y=z[1](e);base=q if k in(0,2) else {k:[w[0]] for k,w in e.items()};o=()   # what the fn captured, copied afresh for each call
            for w in e[v][0]:
                tick();q={k_:[w_[0]] for k_,w_ in base.items()};q[a]=[y];q[x]=[w];r=b[1](q);o+=(r,)
                if k in(0,1):y=r
                elif k==2:y=r+1
            if k==4:return sum(w for w,t in zip(e[v][0],o) if t<4)
            return y if k<3 else sum(o)
        if a in sets(b[0]):return b0(E,d)
        L=lambda *ps:f"(fn [{' '.join(ps)}] {b[0]})"
        return [f"(reduce {L(a,x)} {z[0]} {v})",f"(let [y {z[0]} g {L(a,x)}] (reduce g y {v}))",f"(foldu {L(a,x)} {z[0]} {v})",f"(let [{a} {z[0]}] (reduce + 0 (map {L(x)} {v})))",f"(let [{a} {z[0]}] (reduce + 0 (filter (fn [{x}] (< {b[0]} 4)) {v})))"][k],f
    return do(E,d,I)
def sets(t):
    import re
    return set(re.findall(r'\((?:m?set!?) \(?([a-z]\d+)',t))|set(re.findall(r'&\(?([a-z]\d+)',t))|set(re.findall(r'\((f\d+) ',t))
def b0(E,d):return I(E,0)
def stmt(E,d):
    c=R.randrange(5);vs=[n for n in E if n[0]=='i']
    if c==0:
        n=fresh('i');k=R.randint(1,4);b=stmt(E,d-1)
        def f(e):
            j=0
            while j<k:tick();b[1](e);j+=1
        return f"(let [{n} 0] (while (< {n} {k}) {b[0]} (set! {n} (+ {n} 1))))",f
    if c==1:a,b,x=I(E,d-1),I(E,d-1),I(E,d-1);y=stmt(E,d-1);return f"(when (< {a[0]} {b[0]}) {x[0]} {y[0]})",lambda e:(x[1](e),y[1](e)) if a[1](e)<b[1](e) else None
    return I(E,d)
def do(E,d,last):
    ss=[stmt(E,d-1) for _ in range(R.randint(1,2))];l=last(E,d-1)
    def f(e):
        for s in ss:s[1](e)
        return l[1](e)
    return f"(do {' '.join(s[0] for s in ss)} {l[0]})",f
def prog(d):
    n1,n2,v1,v2,f1,f2=(fresh(c) for c in 'iivvff');p=fresh('i');E={n1:1,n2:1,v1:1,v2:1}
    fb=I({**E,p:1},d-2);body=I({**E,f1:1,f2:1},d)
    def mk(st):
        def call(x):
            q={k:[y] for k,y in st.items()};q[p]=[x];r=fb[1](q);return r,mk(st)   # a call changes only its own copy
        return call
    def run():
        e={n1:[1],n2:[2],v1:[(1,2,3)]};e[v2]=[e[v1][0]];c=mk({k:x[0] for k,x in e.items()});e[f1]=[c];e[f2]=[c]
        r=body[1](e);return (r,e[n1][0],e[n2][0],e[v1][0],e[v2][0])
    return f"(let [{n1} 1 {n2} 2 {v1} [1 2 3] {v2} {v1} {f1} (fn [{p}] {fb[0]}) {f2} {f1} r {body[0]}] [r {n1} {n2} {v1} {v2}])",run
def show(v):return str(v) if isinstance(v,int) else '['+' '.join(map(show,v))+']'
pre="(defn foldu [f init v] (loop [i 0 a init] (if (< i (count v)) (recur (+ i 1) (+ 1 (f a (v i)))) a))) (defmacro mset [x y] `(set! ~x ~y)) (defn add! [&x n] (set! x (+ x n)))\n";progs=[];want=[]
while len(progs)<N:
    t,f=prog(R.randint(3,7));steps=0
    if len(t)>2500 or 'set!' not in t:continue
    try:w=show(f())
    except (Slow,RecursionError):continue
    if len(w)>2000 or any(len(x)>15 for x in w.replace('[',' ').replace(']',' ').split()):continue
    progs.append(t);want.append(w)
src=pre+'\n'.join(f"(println {p})" for p in progs)+"\n(def q [0 0])\n"
env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'}
with tempfile.TemporaryDirectory() as d:
    f=d+'/p.lun';open(f,'w').write(src)
    for b in sys.argv[3:] or ['lunula','lunula-asan','lunula -O']:
        g=subprocess.run([root+'/'+b.split()[0]]+b.split()[1:]+[f],capture_output=True,text=True,env=env);o=g.stdout.split('\n')[:-1]
        for i,(x,y) in enumerate(zip(want,o)):
            if x!=y:print(b,'seed',seed,'MISMATCH\n',progs[i],'\nwant',x,'\ngot ',y);sys.exit(1)
        if g.returncode or len(o)!=N:print(b,'seed',seed,'exit',g.returncode,g.stderr[:800],progs[min(len(o),N-1)]);sys.exit(1)
    leak=pre+"(defn times [f n] (loop [i 0] (if (< i n) (do (f) (recur (+ i 1))) nil)))\n"+'\n'.join(f"(let [f (fn [] {p})] (do (f) (f) (let [a (%live)] (do (times f 5) (if (= (%live) a) nil (println \"LEAK\" {i}))))))" for i,p in enumerate(progs));open(f,'w').write(leak)
    g=subprocess.run([root+'/lunula',f],capture_output=True,text=True)
    if g.stdout or g.returncode:print('seed',seed,g.stdout[:200],g.stderr[:200]);sys.exit(1)
print('vars seed',seed,N,'programs ok')
