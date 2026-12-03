# Random branching programs: a handler that tables on the paused program must give what plain search gives, and tracing must agree with running.
import os,random,subprocess,sys
seed=int(sys.argv[1]);N=int(sys.argv[2]);R=random.Random(seed)
NT=[0]
def fresh():NT[0]+=1;return f'v{NT[0]}'
def e(d,vs):
    c=R.random()
    if d<=0 or c<.2:return R.choice(vs+[str(R.randint(0,3))]) if vs else str(R.randint(0,3))
    if c<.36:return f'(mod ({R.choice("+-*")} {e(d-1,vs)} {e(d-1,vs)}) 4)'
    if c<.46:return f'(if (flip) {e(d-1,vs)} {e(d-1,vs)})'
    if c<.54:return f'(if (< {e(d-1,vs)} {e(d-1,vs)}) {e(d-1,vs)} {e(d-1,vs)})'
    if c<.66:
        v=fresh();return f'(let [{v} {e(d-1,vs)}] {e(d-1,vs+[v])})'
    if c<.74 and vs:
        v=R.choice(vs);return f'(let [{v} {e(d-1,vs)}] {e(d-1,vs)})'
    if c<.80:
        v=fresh();x=fresh();return f'(let [{v} {e(d-1,vs)} {x} (fn [] (do (flip) {e(d-2,vs+[v])}))] (mod (+ ({x}) {e(d-1,vs+[v])}) 4))'
    if c<.85 and vs:
        v=R.choice(vs);return f'(let [{v} (try (let [{v} {e(d-1,vs)}] (if (flip) (raise {e(d-2,vs)}) {e(d-1,vs)})) (catch x{NT[0]} (mod (+ {v} x{NT[0]}) 4)))] {e(d-1,vs)})'
    if c<.90:return f'(handle (mod (+ (ask {e(d-2,vs)}) {e(d-2,[])}) 4) (ask [q] (mod (+ q {e(d-2,vs)}) 4)))'
    if c<.95:
        i,a=fresh(),fresh();return f'((fn again [{i} {a}] (if (< {i} 2) (again (+ {i} 1) {e(d-2,vs+[a])}) {a})) 0 {e(d-1,vs)})'
    return f'(h{R.randint(0,1)} {e(d-1,vs)})'
src=['(defop flip []) (defop ask [q])','(defn h0 [x] (if (flip) (mod (+ x 1) 4) x)) (defn h1 [x] (let [y (if (flip) (mod (* x 2) 4) x)] (h0 y)))',
'(defn plus [a b] (reduce (fn [m [k v]] (assoc m k (+ v (or (get m k) 0)))) a b))',
'(defn plain [f] (handle {(try (f) (catch z 9)) 1} (flip [] k (plus (k true) (k false)))))',
'(defn table [f] (alone (fn [] (let [seen (ref {})] (handle {(try (f) (catch z 9)) 1} (flip [] k (if (contains? @seen k) (@seen k) (let [v (plus (k true) (k false))] (swap! seen assoc k v) v))))))))',
'(defn pairs [f] (alone (fn [] (let [ks (ref [])] (handle {(try (f) (catch z 9)) 1} (flip [] k (do (swap! ks conj k) (plus (k true) (k false))))) (if (> (count @ks) 40) nil (doseq2 @ks))))))'
]
src.insert(2,'(defn doseq2 [ks] (let [rs (map (fn [k] (handle [(k true) (k false)] (flip [] true))) ks)] ((fn again [i] (if (< i (count ks)) (do ((fn again2 [j] (if (< j i) (do (if (= (ks i) (ks j)) (if (and (= (rs i) (rs j)) (= (hash (ks i)) (hash (ks j)))) nil (println io "UNSOUND" i j)) nil) (again2 (+ j 1))) nil)) 0) (again (+ i 1))) nil)) 0)))')
n=0
for _ in range(N):
    b=e(R.randint(3,5),['a'])
    if b.count('(flip)')+b.count('(h')*2>9 or len(b)>1500:continue
    n+=1;src.append(f'(let [f (fn [] (let [a 1] {b}))] (try (do (if (= (plain f) (table f)) nil (println io "DIFF" (plain f) (table f) (quote {b}))) (pairs f) (let [l (%live)] (do (table f) (if (= l (%live)) nil (println io "LEAK" (- (%live) l) (quote {b})))))) (catch e (println io "ERR" e))))')
T=f'/tmp/lunula-table-{os.getpid()}.lun'
open(T,'w').write('\n'.join(src))
for b in ['./lunula','./lunula-asan']:
    p=subprocess.run([b,'-'],stdin=open(T),capture_output=True,text=True,timeout=200)
    if p.returncode or p.stdout:print(b,'FAILED',seed,p.stdout[:1500],p.stderr[:800]);sys.exit(1)
os.remove(T);print('table seed',seed,n,'programs ok')
