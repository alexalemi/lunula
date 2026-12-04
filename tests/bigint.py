#!/usr/bin/env python3
"""Integers past 61 bits against Python's: + - * quot rem mod pow compare, printing and parse-int, around the limb and
61-bit edges, in the interpreter, -O and the asan build."""
import random, subprocess, sys, os, tempfile
seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1; N = int(sys.argv[2]) if len(sys.argv) > 2 else 400
R = random.Random(seed); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EDGES = [0, 1, 2, 3, 2**31, 2**32, 2**60 - 1, 2**60, 2**61, 2**62, 2**63, 2**64, 2**64 - 1, 2**96, 2**128 - 1, 10**18, 10**19, 10**27]
def num():
    r = R.random()
    if r < .35: x = R.choice(EDGES) + R.randint(-3, 3)
    elif r < .55: x = R.randint(0, 2**61)
    elif r < .8: x = R.randint(0, 2**R.randint(62, 300))
    else: x = R.randint(0, 50)
    return -x if R.random() < .5 else x
def quot(a, b): q = abs(a) // abs(b); return q if (a < 0) == (b < 0) else -q
def rem(a, b): return a - b * quot(a, b)
def lit(x): return str(x)
cases = []
for _ in range(N):
    a, b = num(), num(); op = R.randrange(9)
    if op == 0: cases.append((f"(+ {lit(a)} {lit(b)})", a + b))
    elif op == 1: cases.append((f"(- {lit(a)} {lit(b)})", a - b))
    elif op == 2: cases.append((f"(* {lit(a)} {lit(b)})", a * b))
    elif op in (3, 4, 5):
        if b == 0: b = 7
        nm, v = [("quot", quot(a, b)), ("rem", rem(a, b)), ("mod", a % b)][op - 3]
        cases.append((f"({nm} {lit(a)} {lit(b)})", v))
    elif op == 6:
        e = R.randint(0, 40); base = R.choice([2, 3, -3, 10, 2**31 + 1, a]); cases.append((f"(pow {lit(base)} {e})", base ** e))
    elif op == 7: cases.append((f"[(< {lit(a)} {lit(b)}) (= {lit(a)} {lit(b)}) (compare {lit(a)} {lit(b)})]", f"[{'true' if a < b else 'false'} {'true' if a == b else 'false'} {(a > b) - (a < b)}]"))
    else:
        x = a * b; cases.append((f"[(parse-int (str {lit(x)})) (= (- (+ {lit(x)} 1) 1) {lit(x)}) (= (hash (- (+ {lit(x)} 1) 1)) (hash {lit(x)}))]", f"[{x} true true]"))
body = "\n".join(f'(*println* (try (pr-str {e}) (catch e (str "raised " (e :error)))))' for e, _ in cases)
want = [str(v) for _, v in cases]
env = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}
with tempfile.TemporaryDirectory() as d:
    f = d + '/b.lun'; open(f, 'w').write(body + "\n")
    for b in sys.argv[3:] or ['lunula', 'lunula -O', 'lunula-asan']:
        g = subprocess.run([root + '/' + b.split()[0]] + b.split()[1:] + [f], capture_output=True, text=True, env=env)
        got = g.stdout.split('\n')
        for i, (w, (e, _)) in enumerate(zip(want, cases)):
            if i >= len(got) or got[i] != w:
                print(b, 'seed', seed, 'MISMATCH', e, '\nwant', w, '\ngot ', got[i] if i < len(got) else '(nothing)', g.stderr[:400]); sys.exit(1)
        if g.returncode: print(b, 'exit', g.returncode, g.stderr[:400]); sys.exit(1)
print('bigint seed', seed, N, 'cases ok')
