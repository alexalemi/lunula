#!/usr/bin/env python3
"""Integers past 61 bits against Python's: + - * quot rem mod pow compare, printing and parse-int, around the limb and
61-bit edges and with limbs that stress division; as literals and inside compiled functions; in the interpreter, -O,
the asan build, without the fast tier, and as a -c program."""
import random, subprocess, sys, os, tempfile
seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1; N = int(sys.argv[2]) if len(sys.argv) > 2 else 400
R = random.Random(seed); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EDGES = [0, 1, 2, 3, 2**31, 2**32, 2**60 - 1, 2**60, 2**61, 2**62, 2**63, 2**64, 2**64 - 1, 2**96, 2**128 - 1, 10**18, 10**19, 10**27]
LIMBS = [0, 1, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff]
def limbs(): return sum(R.choice(LIMBS) << (32 * i) for i in range(R.randint(1, 6)))
def num():
    r = R.random()
    if r < .15: x = limbs()
    elif r < .35: x = R.choice(EDGES) + R.randint(-3, 3)
    elif r < .55: x = R.randint(0, 2**61)
    elif r < .8: x = R.randint(0, 2**R.randint(62, 300))
    else: x = R.randint(0, 50)
    return -x if R.random() < .5 else x
def quot(a, b): q = abs(a) // abs(b); return q if (a < 0) == (b < 0) else -q
def rem(a, b): return a - b * quot(a, b)
def lit(x): return str(x)
cases = []
for _ in range(N):
    a, b = num(), num(); op = R.randrange(11)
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
    elif op == 9:
        cases.append((f"[(bit-and {a} {b}) (bit-or {a} {b}) (bit-xor {a} {b}) (bit-not {a})]", f"[{a & b} {a | b} {a ^ b} {~a}]"))
    elif op == 10:
        k = R.randint(0, 140); cases.append((f"[(bit-shift-right {a} {k}) (bit-shift-left {a} {k}) (bit-test {a} {k}) (bit-set {a} {k}) (bit-clear {a} {k})]",
            f"[{a >> k} {a << k} {'true' if (a >> k) & 1 else 'false'} {a | (1 << k)} {a & ~(1 << k)}]"))
    else:
        x = a * b; cases.append((f"[(parse-int (str {lit(x)})) (= (- (+ {lit(x)} 1) 1) {lit(x)}) (= (hash (- (+ {lit(x)} 1) 1)) (hash {lit(x)}))]", f"[{x} true true]"))
FN = {"+": lambda a, b: a + b, "-": lambda a, b: a - b, "*": lambda a, b: a * b, "quot": quot, "rem": rem, "mod": lambda a, b: a % b, "bit-and": lambda a, b: a & b, "bit-or": lambda a, b: a | b, "bit-xor": lambda a, b: a ^ b,
      "bit-shift-right": lambda a, b: a >> (abs(b) % 200), "bit-shift-left": lambda a, b: a << (abs(b) % 200)}
fcases = []
for _ in range(N // 2):
    a, b = num(), num(); op = R.choice(list(FN))
    if op in ("quot", "rem", "mod") and b == 0: b = 3
    if op.startswith("bit-shift"): b = abs(b) % 200
    c = FN[op](a, b); d = c + 1
    fcases.append((f"(f{len(fcases)} {lit(a)} {lit(b)})", f"(defn f{len(fcases)} [a b] (let [c ({op} a b) d (+ c 1)] [c d (< c d) (= (- d 1) c) (quot d (if (= b 0) 1 b)) (* c 2)]))",
                   f"[{c} {d} true true {quot(d, b if b else 1)} {c * 2}]"))
lo = -2**60
body = "\n".join(d for _, d, _ in fcases) + "\n(defn edge [a b] [(quot a b) (- a) (abs a) (* a b) (+ a a) (- 0 a b) (pow a 3) (bit-shift-left b 62) (parse-int (str a (abs b)))])\n"
body += "\n".join(f'(*println* (try (pr-str {e}) (catch e (str "raised " (e :error)))))' for e, _ in cases)
body += "\n" + "\n".join(f'(*println* (try (pr-str {e}) (catch e (str "raised " (e :error)))))' for e, _, _ in fcases)
for a, b in [(lo, -1), (lo, 1), (2**60 - 1, -1), (lo, lo)]:
    cases.append((None, f"[{quot(a, b)} {-a} {abs(a)} {a * b} {a + a} {0 - a - b} {a ** 3} {b << 62} {int(str(a) + str(abs(b)))}]"))
    body += f"\n(*println* (pr-str (edge {a} {b})))"
cases.append((None, "[1180591620717411303424 1180591620717411303424 true]"))
body += "\n(def K 1180591620717411303424)(defn kk [] [K (* 1024 (pow 2 60)) (= K (pow 2 70))])(*println* (pr-str (kk)))"
want = [str(v) for _, v in cases[:N]] + [w for _, _, w in fcases] + [v for _, v in cases[N:]]
cases = cases[:N] + [(e, w) for e, _, w in fcases] + [("edge/const", v) for _, v in cases[N:]]
env = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}
with tempfile.TemporaryDirectory() as d:
    f = d + '/b.lun'; open(f, 'w').write(body + "\n")
    for b in sys.argv[3:] or ['lunula', 'lunula -O', 'lunula-asan', 'LN_NOFAST=1 lunula -O', '-c']:
        if b == '-c':
            x = d + '/bx'; c = subprocess.run([root + '/lunula', 'build', f, x], capture_output=True, text=True)
            if c.returncode: print('-c failed', c.stderr[:400]); sys.exit(1)
            g = subprocess.run([x], capture_output=True, text=True, env=env)
        else:
            e2 = dict(env); w = b.split()
            while '=' in w[0]: k, v = w.pop(0).split('=', 1); e2[k] = v
            g = subprocess.run([root + '/' + w[0]] + w[1:] + [f], capture_output=True, text=True, env=e2)
        got = g.stdout.split('\n')
        for i, (w, (e, _)) in enumerate(zip(want, cases)):
            if i >= len(got) or got[i] != w:
                print(b, 'seed', seed, 'MISMATCH', e, '\nwant', w, '\ngot ', got[i] if i < len(got) else '(nothing)', g.stderr[:400]); sys.exit(1)
        if g.returncode: print(b, 'exit', g.returncode, g.stderr[:400]); sys.exit(1)
print('bigint seed', seed, N, 'cases ok')
