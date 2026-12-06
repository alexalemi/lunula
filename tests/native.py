# Compiled code against the interpreter: numeric programs with mixed kinds, overflow, errors, vectors, closures, effects and tracing.
import os,random,subprocess,sys,tempfile
root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)));seed=int(sys.argv[1]);N=int(sys.argv[2]);R=random.Random(seed)
nv=[0]
def fresh():nv[0]+=1;return f'v{nv[0]}'
NUM=['0','1','2','3','-1','7','0.5','-2.25','1e300','1e-300','576460752303423487','-576460752303423488','100000007','1.0']
def coll(d,vs): # collections called, read and compared in a chain: compiled code answers these with no call
    k=R.random();i=R.choice(["0","1","2","3","-1","0.5",num(d-2,vs)])
    if k<.3:
        v=fresh();return f'(let [{v} [{num(d-2,vs)} {num(d-2,vs)} {num(d-2,vs)}]] (+ ({v} {i}) ({v} (+ 1 ({v} 0)))))'
    if k<.45:return f'([{num(d-2,vs)} {num(d-2,vs)}] {i})'
    if k<.6:return f'({{:a {num(d-2,vs)} 1 {num(d-2,vs)}}} {R.choice([":a","1",":b",i])})'
    if k<.7:return f'(:a {{:a {num(d-2,vs)}}})'
    if k<.8:return f'(get [{num(d-2,vs)} {num(d-2,vs)}] {i})'
    if k<.9:return f'(if ({R.choice(["<","<=",">",">="])} {num(d-2,vs)} {num(d-2,vs)} {num(d-2,vs)}) {num(d-1,vs)} {num(d-1,vs)})'
    v=fresh();return f'(let [{v} (assoc [{num(d-2,vs)} 0 {num(d-2,vs)}] 1 {num(d-2,vs)})] (+ ({v} 1) (count (conj {v} ({v} {i})))))'
def hmap(d,vs): # a hashed map (more than 16 keys) with int keys: compiled code finds the key itself, and replaces a value in place when only it holds the map
    k=R.random();i=R.choice(["0","3","6","21","22","117","-1","0.5","576460752303423487",num(d-2,vs)]);x=num(d-2,vs)
    if k<.2:return f'(get gm {i} {x})'
    if k<.3:return f'(+ (gm {i}) {x})'
    if k<.45:
        v=fresh();return f'(let [{v} (assoc gm {i} {x})] (+ (get {v} {i} 0) (count {v}) (get gm {i} 0)))'
    if k<.6:
        v=fresh();return f'(let [{v} (tl 40 {R.choice(["17","23","40"])})] (+ (get (assoc {v} {i} {x}) {i} 1) (get {v} {R.choice(["0","3","22","100"])} 0)))'
    if k<.8:return f'(get (assoc (tl {R.choice(["5","40"])} 23) {i} {x}) {i} 0)'
    if k<.9:return f'(count (assoc (tl 40 23) {i} [{x}]))'
    return f'(+ {x} (count (assoc gs {i} 1)))'
def vary(d,vs): # & rest and several arities called from compiled code (any count: some raise), apply, a native in tail position
    k=R.random();xs=[num(d-2,vs) for i in range(R.choice([0,1,1,2,2,3,4]))]
    if k<.12: # mapcat with a vector written out: its items are put one by one
        return f'(reduce + 0 (mapcat (fn [q] (if (< q {num(d-2,vs)}) [q (+ q {num(d-2,vs)})] (if (= q 2) [] [{num(d-2,vs)}]))) [{num(d-2,vs)} 2 {num(d-2,vs)}]))'
    if k<.24: # a key vector read then written: built once
        v,w=fresh(),fresh();return f'(let [{v} {num(d-2,vs)} {w} {num(d-2,vs)} m {{[1 2] 5 [{v} 2] 6}} s (get m [{v} {w}] 0)] (+ s (count (assoc m [{v} {w}] s)) (get (assoc m [{v} 2] 7) [{v} {w}] 3) (if (contains? m [{w} {v}]) (get (dissoc m [{w} {v}]) [{w} {v}] 9) 1)))'
    if k<.3: # the same key in a loop (written in the recur), in one arm of an if, under update, in a function copied in twice
        v,w,m,t=fresh(),fresh(),fresh(),fresh();x,y=num(d-2,vs),num(d-2,vs);c=R.random()
        if c<.25:return f'(loop [{v} 0 {m} {{[1 2] 5 [{x} 2] 1}} {w} 0] (if (< {v} 4) (let [{t} (get {m} [{v} 2] {y})] (recur (+ {v} 1) (assoc {m} [{v} 2] (+ {t} 1)) (+ {w} {t}))) (+ {w} (count {m}) (get {m} [1 2] 0))))'
        if c<.5:return f'(let [{v} {x} {m} {{[1 2] 5 [{v} 2] 3}} {t} (get {m} [{v} 2] 0)] (if (< {t} {y}) (count (assoc {m} [{v} 2] {y})) (+ {t} (count {m}))))'
        if c<.75:return f'(let [{v} {x} {m} {{[1 2] 5}}] (if (contains? {m} [{v} 2]) (get (update {m} [{v} 2] inc) [{v} 2]) (+ (count (update {m} [{v} 2] (fnil inc 0))) (get (assoc {m} [{v} 2] 4) [{v} 2]))))'
        return f'(let [{v} {x} {m} (hk (hk (hk {{[1 2] 5}} {v} 2) {v} 2) 1 {y})] (+ (count {m}) (get {m} [{v} 2] 0) (get {m} [1 2] 0)))'
    if k<.45:return f'(hv {" ".join(xs)})'
    if k<.6:return f'(hm {" ".join(xs)})'
    if k<.8:return f'(apply {R.choice(["+","max","hv","hm","[1 2 3]","*"])} {" ".join(xs)} {R.choice(["[]","[1]","[2 3]","nil","(range 3)",f"[{num(d-2,vs)} {num(d-2,vs)}]"])})'
    return f'(ht {R.choice(["+","max","hv","hm","-","quot"])} {num(d-2,vs)} {num(d-2,vs)})'
def wvec(d,vs): # a vector written out and taken apart (nth, get, a pattern, count, match), through functions with pattern parameters; some escape
    k=R.random();x,y,z=[f'({R.choice("+-*")} {num(d-2,vs)} {R.choice("123")})' if R.random()<.7 else num(d-2,vs) for _ in range(3)];v,w=fresh(),fresh();i=R.choice(["0","1","2","3","-1"]) # mostly ints the code knows: such a vector is not made until it is needed whole
    if k<.15:return f'(let [{v} [{x} {y}]] (+ (nth {v} 0) (get {v} {i} 7) (count {v}) (nth {v} 1)))'
    if k<.3:return f'(let [[{v} {w}] (wp [{x} {y}] [{z} 2])] (+ {v} {w}))'
    if k<.45:return f'(let [{v} (wt (wp [{x} 1] [{y} {z}])) {w} (wp {v} {v})] (+ (nth {w} 0) (nth {v} 1) (get {w} {i} 0)))'
    if k<.55:return f'(let [{v} [{x} {y} {z}]] (match {v} [0 q] q [1 q r] (+ q r) [q r s] (- q s)))'
    if k<.65:return f'(let [{v} [{x} {y}]] (if {test(d-2,vs)} (nth {v} {i}) (+ (count (conj {v} 1)) (get {{[1 2] 3 [0 0] 4}} {v} 0) (if (= {v} [3 2.5]) 1 0))))'
    if k<.75:return f'(let [{v} [{x} {y}] {w} (ask (nth {v} 0))] (+ {w} (nth {v} 1) (first {v})))'
    if k<.85:return f'((fn again [{v} {w}] (if (< (nth {w} 0) 4) (again (+ {v} (nth {w} 1)) (wp {w} [1 {y}])) (+ {v} (nth {w} 1)))) 0 [0 {x}])'
    return f'(let [{v} (wp [{x} {y}] [1 {z}])] (+ (quot (nth {v} 0) {R.choice(["0","1","2"])}) (nth {v} 1) (nth {v} {i})))'
def num(d,vs):
    c=R.random()
    if d>0 and c>.2 and R.random()<.15:
        k=R.random();return coll(d,vs) if k<.3 else hmap(d,vs) if k<.5 else wvec(d,vs) if k<.75 else vary(d,vs)
    if d<=0 or c<.2:return R.choice(vs) if vs and R.random()<.7 else R.choice(NUM[:8] if R.random()<.8 else NUM)
    if c<.48:return f'({R.choice("+-**")} {num(d-1,vs)} {num(d-1,vs)})'.replace('**','*')
    if c<.58:
        o=R.choice(["quot","rem","mod","/","min","max","quot","rem","mod","bit-and","bit-or","bit-xor","shl","shr","k"])
        if o=="shl" or o=="shr":return f'(bit-shift-{"left" if o=="shl" else "right"} {num(d-1,vs)} {R.choice(["0","1","3","7","58","60","61","70"]) if R.random()<.6 else "(bit-and "+num(d-1,vs)+" 63)"})'
        if o=="k":return f'({R.choice(["quot","rem","mod","bit-and","bit-or","bit-xor","*","*"])} {num(d-1,vs)} {R.choice(["0","1","-1","2","7","-7","255","65535","2147483647","-2147483648","1000003"])})'
        return f'({o} {num(d-1,vs)} {num(d-1,vs)})'
    if c<.61:return f'(sqrt {num(d-1,vs)})'
    if c<.71:return f'(if {test(d-1,vs)} {num(d-1,vs)} {num(d-1,vs)})'
    if c<.77:
        v=fresh();return f'(let [{v} {num(d-1,vs)}] {num(d-1,vs+[v])})'
    if c<.80 and vs:
        v=R.choice([x for x in vs if x[0]!='i'] or vs);return f'(let [{v} {num(d-1,vs)}] {num(d-1,vs)})'
    if c<.87:
        i,a='i'+fresh(),fresh();return f'((fn again [{i} {a}] (if (< {i} {R.randint(2,6)}) (again (+ {i} {R.choice(["1","1","0.5","1.0"])}) {num(d-1,vs+[i,a])}) {a})) {R.choice(["0","0.0","0"])} {num(d-1,vs)})'
    if c<.90:return f'(h{R.randint(0,3)} {num(d-1,vs)})'
    if c<.93:return f'(nth [{num(d-2,vs)} {num(d-2,vs)} {num(d-2,vs)}] {R.choice(["0","1","2","3",num(d-2,vs)])})'
    if c<.95:
        v=fresh();return f'(let [{v} (fn [q] (+ q {num(d-2,vs)}))] ({v} {num(d-1,vs)}))'
    if c<.965:return f'(count (conj [{num(d-2,vs)}] {num(d-2,vs)}))'
    if c<.98:return f'(ask {num(d-1,vs)})'
    return f'(get {{:a {num(d-2,vs)}}} {R.choice([":a",":b"])})'
def test(d,vs):
    c=R.random()
    if c<.75 or d<=0:return f'({R.choice(["<","<=",">",">=","=","<"])} {num(d-1,vs)} {num(d-1,vs)})'
    if c<.80:return f'(= ([1 1.0 2 :a nil "1" [1] 576460752303423488 0.5 7] {R.choice(["0","1","2","3","4","5","6","7","8","9"])}) {num(d-1,vs)})' # an element of any kind against a number the code may know is an int
    if c<.85:return f'(not {test(d-1,vs)})'
    return f'({R.choice(["and","or"])} {test(d-1,vs)} {test(d-1,vs)})'
src=['(%defop ask [x])','(defn wp [[a b] [c d]] [(+ a c) (* b d)])','(defn wt [[y x]] [(- x) y])','(def gm (reduce (fn [m i] (assoc m (* i 3) i)) {} (range 40)))','(def gs (into #{} (range 40)))','(defn tl [n k] ((fn again [i m] (if (< i n) (let [j (mod (* i 7) k)] (again (+ i 1) (assoc m j (+ 1 (get m j 0))))) m)) 0 {}))','(defn h0 [x] (if (< x 10) (+ x 1) (if (> x 900) x (if (< x 901) (h0 (- x 7)) x))))','(defn h1 [x] ((fn again [i s] (if (< i 3) (again (+ i 1) (* s 0.5)) s)) 0 x))','(defn h2 [x] ((fn again [c x] (if (< c 4) (again (+ c 1) (+ x (+ c 1))) x)) 0 x))','(defn h3 [n] (if (< n 2) n (if (< n 12) (+ (h3 (- n 1)) (h3 (- n 2))) 5)))','(defn hv [x & r] (if (< x 0) (+ x (count r)) (+ x (apply + r))))','(defn hm ([a] (* a 2)) ([a b] (- a b)) ([a b & c] (+ a b (count c))))','(defn ht [f a b] (f a b))','(defn hk [m x y] (let [s (get m [x y] 0)] (assoc m [x y] (+ s 1))))']
for j in range(N):
    b=num(R.randint(3,6),['a','b'])
    if len(b)>900:b='(+ a b)'
    src.append(f'(defn p{j} [a b] {b})')
    args=[R.choice(NUM+['[1]',':k','nil','"s"']) for _ in range(4)]
    for x,y in ((args[0],args[1]),(args[2],args[3]),('3','2.5'),('2','5')):
        src.append(f'(*println* {j} (try (%handle (p{j} {x} {y}) (ask [q] (* q 2))) (catch e (str "raised " (pr-str e)))))')
    src.append(f'(*println* {j} (try (%handle (p{j} 1 2) (ask [q] k [(k 1) (k 0.5)])) (catch e (str "raised " (pr-str e)))))')
    src.append(f'(*println* {j} (try (%handle (p{j} 3 [1]) (ask [q] q)) (catch e (str "raised " (pr-str e)))))')
src.append('(*println* (let [f (fn [] (do '+' '.join(f'(try (%handle (p{j} 3 2.5) (ask [q] k (k q))) (catch e 0)) (try (p{j} 1e300 [1]) (catch e 0))' for j in range(min(N,25)))+' nil))] (do (f) (f) (let [a (%live)] (do (f) (f) (- (%live) a))))))')
src=[l for l in src if not l.startswith('(*println*')]+['(defn main []']+[l.replace('(*println* ','(*println* ') for l in src if l.startswith('(*println*')]+[')']
if os.environ.get("SRC"):open(os.environ["SRC"],"w").write("\n".join(src));sys.exit()
with tempfile.TemporaryDirectory() as d:
    f=d+'/p.lun';open(f,'w').write('\n'.join(src))
    a=subprocess.run([root+'/lunula-asan',f],capture_output=True,text=True,timeout=200,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
    b=subprocess.run([root+'/tests/native',f],capture_output=True,text=True,timeout=200,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
    c=subprocess.run([root+'/lunula',f],capture_output=True,text=True,timeout=200,env={**os.environ,'LN_NOINLINE':'1'}) # every call a call: copying a function into its callers changes nothing
    if c.stdout!=a.stdout or c.returncode!=a.returncode:print('seed',seed,'copied functions change the output');b=c
    c=subprocess.run([root+'/lunula',f],capture_output=True,text=True,timeout=200,env={**os.environ,'LN_NOINLINE':'2'}) # nothing copied at all: no built-in's body, no fn that let binds
    if c.stdout!=a.stdout or c.returncode!=a.returncode:print('seed',seed,'copies of any kind change the output');b=c
    if a.stdout!=b.stdout or a.returncode!=b.returncode or not a.stdout.endswith('0\n'):
        for x,y in zip(a.stdout.split('\n'),b.stdout.split('\n')):
            if x!=y:
                print('seed',seed,'MISMATCH',x,'| native',y);k=x.split()[0];print([l for l in src if l.startswith(f'(defn p{k} ')]);break
        else:print('seed',seed,a.returncode,b.returncode,a.stderr[-600:],b.stderr[:1500],a.stdout[-60:],b.stdout[-60:])
        sys.exit(1)
    r=a.stdout.count('raised');print('native seed',seed,N,'programs ok;',r,'raised')
