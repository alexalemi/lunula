# The fast tier against the interpreter: sets of int functions that call each other, overflow, divide by 0 and -1,
# recurse deep, take a tail call to another function, and meet floats, nil and vectors where they expected ints.
# Three runs must print the same: the interpreter (ASan), the compiled program, and the compiled program without the
# fast tier (LN_NOFAST). The compiled program must also have fast functions, or the test tests nothing: the C names each
# function that has a fast tier (`// fast: f0`), and the program's own are counted, not the prelude's built with it.
import os, random, re, subprocess, sys, tempfile
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
seed, N = int(sys.argv[1]), int(sys.argv[2])
R = random.Random(seed)
nv = [0]
def fresh():
    nv[0] += 1
    return f'v{nv[0]}'
BIG = ['-1152921504606846976', '576460752303423487', '-576460752303423488', '1152921504606846975', '-1', '0', '1', '2', '3', '7', '1000003']

def expr(d, vs, fns, me):
    c = R.random()
    if d <= 0 or c < .2:
        return R.choice(vs) if R.random() < .7 else R.choice(BIG[4:] if R.random() < .8 else BIG)
    if c < .45: return f'({R.choice("+-*")} {expr(d-1, vs, fns, me)} {expr(d-1, vs, fns, me)})'
    if c < .55:
        o = R.choice(["quot", "rem", "mod", "min", "max", "quot", "rem", "mod", "bit-and", "bit-or", "bit-xor", "shl", "shr", "k"])
        if o in ("shl", "shr"):  # a count that is a constant, or kept small: 2^1000003 is a long print
            return f'(bit-shift-{"left" if o == "shl" else "right"} {expr(d-1, vs, fns, me)} {R.choice(["0", "1", "3", "7", "58", "60", "61", "70"]) if R.random() < .6 else "(bit-and " + expr(d-1, vs, fns, me) + " 63)"})'
        if o == "k":  # the right operand in the instruction
            return f'({R.choice(["quot", "rem", "mod", "bit-and", "bit-or", "bit-xor", "*", "*"])} {expr(d-1, vs, fns, me)} {R.choice(["0", "1", "-1", "2", "7", "-7", "255", "65535", "2147483647", "-2147483648", "1000003"])})'
        return f'({o} {expr(d-1, vs, fns, me)} {expr(d-1, vs, fns, me)})'
    if c < .68: return f'(if ({R.choice(["<", "<=", ">", ">=", "=", "not="])} {expr(d-1, vs, fns, me)} {expr(d-1, vs, fns, me)}) {expr(d-1, vs, fns, me)} {expr(d-1, vs, fns, me)})'
    if c < .76:
        v = fresh()
        return f'(let [{v} {expr(d-1, vs, fns, me)}] {expr(d-1, vs + [v], fns, me)})'
    if c < .82:
        return f'(inc {expr(d-1, vs, fns, me)})'
    if not fns: return R.choice(vs)
    j = R.choice(fns)  # a call: the first argument is the fuel, one less
    return f'(f{j[0]} (- n 1) ' + ' '.join(expr(d-2, vs, fns, me) for _ in range(j[1] - 1)) + ')'

fns = [(i, R.randint(1, 3)) for i in range(R.randint(2, 5))]
src = []
for i, k in fns:
    ps = ['n'] + [f'x{t}' for t in range(1, k)]
    base = expr(2, ps, [], i)
    body = expr(R.randint(2, 4), ps, fns, i)
    if R.random() < .3:  # a tail call to another function
        j = R.choice(fns)
        body = f'(f{j[0]} (- n 1) ' + ' '.join(expr(1, ps, [], i) for _ in range(j[1] - 1)) + ')'
    src.append(f'(defn f{i} [{" ".join(ps)}] (if (< n 1) {base} {body}))')
src.append('(defn deep [n] (if (= n 0) 0 (+ 1 (deep (- n 1)))))')
src.append('(defn lp [n s] (if (= n 0) s (lp (- n 1) (mod (+ (* s 31) n) 1000003))))')
calls = []
for _ in range(N):
    i, k = R.choice(fns)
    fuel = R.choice(['0', '1', '3', '5', '8', '11'])
    args = [R.choice(BIG + ['2.5', 'nil', '[1]', '0.0']) if R.random() < .15 else R.choice(BIG) for _ in range(k - 1)]
    calls.append(f'(f{i} {fuel} {" ".join(args)})')
calls += ['(deep 1000)', '(deep 30000)', '(deep 10000000)', '(deep 2.0)', '(lp 100000 1)', '(lp 10 2.5)']
src.append('(defn main []')
for c in calls:
    src.append(f'  (*println* (try {c} (catch e (str "raised " (pr-str (if (map? e) (e :error) e))))))')
src.append(')')
text = '\n'.join(src) + '\n'
if os.environ.get('SRC'):
    open(os.environ['SRC'], 'w').write(text); sys.exit()
with tempfile.TemporaryDirectory() as d:
    f = d + '/p.lun'
    open(f, 'w').write(text)
    env = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}
    c = subprocess.run([root + '/lunula', 'build', f], capture_output=True, text=True, timeout=200, env=env).stdout
    mine = {f'f{i}' for i, _ in fns} | {'deep', 'lp'}
    named = re.findall(r'^// fast: (\S+)$', c, re.M)
    nf, npre = len(mine & set(named)), len(set(named) - mine)
    a = subprocess.run([root + '/lunula-asan', f], capture_output=True, text=True, timeout=300, env=env)
    b = subprocess.run([root + '/tests/native', f], capture_output=True, text=True, timeout=300, env=env)
    s = subprocess.run([root + '/tests/native', f], capture_output=True, text=True, timeout=300, env={**env, 'LN_NOFAST': '1'})
    c = subprocess.run([root + '/lunula', f], capture_output=True, text=True, timeout=300, env={**env, 'LN_NOINLINE': '1'})  # every call a call
    c2 = subprocess.run([root + '/lunula', f], capture_output=True, text=True, timeout=300, env={**env, 'LN_NOINLINE': '2'})  # nothing copied at all
    for name, x in (('fast', b), ('no fast', s), ('no copies', c), ('no copies of any kind', c2)):
        if x.stdout != a.stdout or x.returncode != a.returncode:
            for i, (p, q) in enumerate(zip(a.stdout.split('\n'), x.stdout.split('\n'))):
                if p != q:
                    print(f'fast seed {seed} MISMATCH ({name}) at {calls[i] if i < len(calls) else i}: interpreter {p} | {name} {q}')
                    break
            else:
                print(f'fast seed {seed} ({name}) exit {a.returncode} vs {x.returncode}\n{x.stderr[-800:]}')
            print(text)
            sys.exit(1)
    if nf == 0 or sum(n in mine for n in named) != nf:
        print(f'fast seed {seed}: no function of the program has a fast tier, or one is listed twice: {named}\n{text}'); sys.exit(1)
    print(f'fast seed {seed}: {len(calls)} calls agree; {nf} of {len(mine)} functions fast (and {npre} of the prelude); {a.stdout.count("raised")} raised')
