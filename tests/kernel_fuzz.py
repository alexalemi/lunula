"""Random programs over run and the kernel (answer, with-state, yields, all-results, try, raise, and runs stepped by
hand through all three outcomes, some frozen and thawed at each question), each run twice:
with the in-place shortcut and without it (LN_NOINPLACE=1), and the outputs compared (rule 3: a shortcut never
changes a result). Usage: python3 tests/kernel_fuzz.py SEED COUNT"""
import os, random, subprocess, sys
seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
N = int(sys.argv[2]) if len(sys.argv) > 2 else 200
R = random.Random(seed)
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
cnt = [0]

def fresh(p):
    cnt[0] += 1
    return f"{p}{cnt[0]}"

def expr(d, env):
    """env: list of (kind, name): 'q' answer question (1 arg), 'st' state, 'y' yield, 'c' choose."""
    if d <= 0 or R.random() < 0.2:
        if env and R.random() < 0.4:
            return ask(d, env)
        return str(R.randint(0, 9))
    t = R.choice(['+', '+', 'ask', 'ask', 'try', 'raise', 'answer', 'state', 'yields', 'search', 'let', 'if', 'step', 'memo', 'lazy'])
    if t == '+':
        return f"(+ {expr(d-1, env)} {expr(d-1, env)})"
    if t == 'ask' and env:
        return ask(d, env)
    if t == 'try':
        e = fresh('e')
        return f"(try {expr(d-1, env)} (catch {e} (+ 100 (if (number? {e}) {e} 7))))"
    if t == 'raise':
        return f"(if (< {expr(d-1, env)} 3) (raise {R.randint(0, 9)}) {expr(d-1, env)})"
    if t == 'answer':
        q, x = fresh('q'), fresh('x')
        return f"(answer (run (fn [{q}] {expr(d-1, env + [('q', q)])})) (fn [{x}] (+ {x} {expr(d-2, env + [('v', x)])})))"
    if t == 'state':
        s = fresh('st')
        return f"(with-state [{s} {R.randint(0, 5)}] {expr(d-1, env + [('st', s)])})"
    if t == 'yields':
        y = fresh('y')
        return f"(reduce + 0 (yields (fn [{y}] {expr(d-1, env + [('y', y)])})))"
    if t == 'search':
        c = fresh('c')
        return f"(count (all-results (fn [{c}] {expr(d-1, env + [('c', c)])})))"
    if t == 'step':  # (r done ask failed) by hand: each question answered x+n, the run kept frozen or not
        q, st, k, x, e = fresh('q'), fresh('step'), fresh('k'), fresh('x'), fresh('e')
        nxt = f"(thaw (freeze ({k} (+ {x} {R.randint(0, 3)}))))" if R.random() < 0.5 else f"({k} (+ {x} {R.randint(0, 3)}))"
        return (f"((fn {st} [r] (r (fn [v] v) (fn [{k} {x}] ({st} {nxt})) (fn [{e}] (+ 200 (if (number? {e}) {e} 7)))))"
                f" (run (fn [{q}] {expr(d-1, env + [('q', q)])})))")
    if t == 'memo':  # a kept value must be what another call gives (compared with %fz-memo as identity); later calls sit inside runs, tries and searches
        m, z = fresh('m'), fresh('z')
        return f"(let [{m} (%fz-memo (fn [{z}] (+ {z} {expr(d-1, env)})))] (+ ({m} 0) {expr(d-1, env + [('m', m)])}))"
    if t == 'lazy':
        l = fresh('l')
        return f"(let [{l} (%fz-lazy (fn [] {expr(d-1, env)}))] (+ ({l}) ({l})))"
    if t == 'let':
        v = fresh('v')
        return f"(let [{v} {expr(d-1, env)}] {expr(d-1, env + [('v', v)])})"
    if t == 'if':
        return f"(if (< {expr(d-1, env)} 5) {expr(d-1, env)} {expr(d-1, env)})"
    return str(R.randint(0, 9))

def ask(d, env):
    k, n = R.choice(env)
    if k == 'q':
        return f"({n} {expr(d-1, env)})"
    if k == 'st':
        return R.choice([f"({n})", f"(do ({n} {expr(d-1, env)}) {R.randint(0, 3)})"])
    if k == 'y':
        v = fresh('w')
        return f"(let [{v} {expr(d-1, env)}] ({n} {v}) {v})"
    if k == 'm':
        return f"({n} {R.randint(0, 2)})"
    if k == 'c':
        r = R.random()  # few branches each: the number of results multiplies
        return f"({n} [{expr(d-1, env)} {expr(d-1, env)}])" if r < 0.25 else f"({n} [{expr(d-1, env)}])" if r < 0.9 else f"({n} [])"
    return n

progs = [expr(5, []) for _ in range(N)]
CACHED = '(def %fz-memo memoize) (defn %fz-lazy [f] (let [l (lazy (f))] (fn [] (force l))))\n'
PLAIN = '(def %fz-memo identity) (defn %fz-lazy [f] f)\n'
src = '(defn %show [f] (try (pr-str (f)) (catch e (str "raised " (pr-str e)))))\n(defn main []\n' + ''.join(f'(println (%show (fn [] {p})))\n' for p in progs) + ')\n'
path = os.path.join(root, f'.kfuzz{seed}.lun')
open(path, 'w').write(CACHED + src)
plain = os.path.join(root, f'.kfuzz{seed}p.lun')
open(plain, 'w').write(PLAIN + src)

def run(env, *flags, file=None):
    e = dict(os.environ)
    e.update(env)
    return subprocess.run([os.path.join(root, os.environ.get('LN', 'lunula')), *flags, file or path], capture_output=True, text=True, timeout=600, env=e, cwd=root)

a = run({})
b = run({'LN_NOINPLACE': '1'})
c = run({}, '-O')
d = run({}, file=plain)
os.remove(path); os.remove(plain)
for name, x in [('in place', a), ('-O', c), ('caches', d)]:
    if x.stdout != b.stdout or x.returncode != b.returncode:
        la, lb = x.stdout.splitlines(), b.stdout.splitlines()
        for i, p in enumerate(progs):
            u = la[i] if i < len(la) else '<missing> ' + x.stderr[-300:]
            v = lb[i] if i < len(lb) else '<missing> ' + b.stderr[-300:]
            if u != v:
                print(f"MISMATCH ({name}) seed {seed} #{i}\n{p}\n{name}: {u}\nwritten: {v}")
                sys.exit(1)
        print(f"MISMATCH ({name}) seed {seed}: exit {x.returncode} vs {b.returncode}\n{x.stderr[-500:]}")
        sys.exit(1)
if b.returncode != 0 or len(b.stdout.splitlines()) != N:
    print(f"kernel fuzz seed {seed}: the programs did not all run (exit {b.returncode}, {len(b.stdout.splitlines())} of {N} lines)\n{b.stderr[-500:]}")
    sys.exit(1)
raised = sum(1 for l in b.stdout.splitlines() if l.startswith('raised'))
print(f"kernel fuzz seed {seed} {N} programs ok; {raised} raised")
