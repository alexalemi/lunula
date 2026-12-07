#!/usr/bin/env python3
"""The live notebook reruns only what it must: after every edit its page must be the one a fresh `lunula notebook` makes.
usage: tests/notebook-live.py [random edits] [seed]"""
import os, random, re, subprocess, sys, tempfile, time, urllib.request
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
L = os.environ.get("LUNULA", "./lunula")
N = int(sys.argv[1]) if len(sys.argv) > 1 else 60
seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
d = tempfile.mkdtemp()
nb, port, tick = d + "/n.lun", 20000 + (os.getpid() * 7) % 20000, [time.time() - 1e6]
log = open(d + "/log", "w+")

def put(name, text):  # every save has an mtime of its own
    with open(d + "/" + name, "w") as f: f.write(text)
    tick[0] += 1; os.utime(d + "/" + name, (tick[0], tick[0]))
def save(cells): put("n.lun", ";; # T\n\n" + "\n\n".join(cells) + "\n")
def get(path): return urllib.request.urlopen(f"http://127.0.0.1:{port}{path}", timeout=60).read().decode()
def strip(h):  # of two undefined names in a cell, either may be the one reported
    return re.sub(r">undefined: \S+", ">undefined", re.sub(r"<script>\{const v=.*?</script>", "", h, flags=re.S))
def ran():
    log.flush()
    with open(d + "/log") as f: ls = [l for l in f.read().splitlines() if l.startswith("built")]
    return int(re.search(r"ran (\d+) of", ls[-1]).group(1)), len(ls)
def fresh():
    subprocess.run([L, "notebook", nb, "-o", d + "/f.html"], check=True, stdout=subprocess.DEVNULL)
    with open(d + "/f.html") as f: return strip(f.read())
bad = 0
def check(what, want=None):
    global bad
    a, b = strip(get("/")), fresh()
    if a != b:
        bad += 1; print("notebook-live: not as a fresh run:", what)
        outs = lambda h: re.findall(r"<output.*?</div>", h, flags=re.S)
        for x, y in zip(outs(a), outs(b)):
            if x != y: print("  live ", x[:300], "\n  fresh", y[:300])
    if want is not None and ran()[0] != want: bad += 1; print(f"notebook-live: {what}: ran {ran()[0]} cells, not {want}")

save(["1"])
srv = subprocess.Popen([L, "notebook", nb, "--serve", str(port)], stdout=log, stderr=subprocess.STDOUT)
try:
    for _ in range(200):
        try: get("/version"); break
        except OSError: time.sleep(0.05)

    def edits(*steps):
        for what, cells, want in steps: save(cells); check(what, want)
    A = ["(def a 1)", "(def b (* a 10))", "(defn f [x] (+ x b))", "(f 5)", "(def z 9)", "(inc z)"]
    edits(("first", A, 6), ("no change", A, 0), ("prose", A[:3] + [";; hello"] + A[3:], 0), ("a comment", A[:1] + ["(def b ; x\n  (* a 10))"] + A[2:], 0),
          ("a leaf", A[:5] + ["(+ z 2)"], 1), ("upstream", ["(def a 2)"] + A[1:-1] + ["(+ z 2)"], 4), ("the same data", ["(def a (+ 1 1))"] + A[1:-1] + ["(+ z 2)"], 1),
          ("deleted", A[1:], None), ("back", A, None), ("raises", ["(def a (+ 1 :x))"] + A[1:], None), ("mended", A, None),
          ("moved down", A[1:] + A[:1], None), ("moved back", A, None), ("unreadable", A[:2] + ["(defn f ["], None), ("readable", A, 0),
          ("hidden", A[:5] + [";; @hide-code\n(inc z)"], 0), ("quiet", A[:5] + ["(inc z) ;"], 1))
    edits(("twice", ["(def x 1)", "(+ x 0)", "(def x 2)", "(+ x 0)", "(+ x 1)"], None), ("twice, edited between", ["(def x 1)", "(+ x 5)", "(def x 2)", "(+ x 0)", "(+ x 1)"], None),
          ("second gone", ["(def x 1)", "(+ x 5)", "(+ x 0)"], None), ("one put above", ["(def x 7)", "(+ x 4)", "(def x 1)", "(+ x 5)"], None), ("same cell twice", ["(def x 7)", "x", "x"], None))
    edits(("macro", ["(defmacro m [e] `(+ 1 ~e))", "(m 2)"], None), ("macro edited", ["(defmacro m [e] `(+ 10 ~e))", "(m 2)"], 2), ("macro gone", ["(m 2)"], None),
          ("calls later", ["(defn f [] (g))", "(defn g [] 1)", "(f)"], None), ("later first", ["(defn g [] 1)", "(defn f [] (g))", "(f)"], None), ("callee edited", ["(defn g [] 2)", "(defn f [] (g))", "(f)"], 3),
          ("takes *names*", ["(defn say [x] (*println* x) x)", "(defn twice [x] (say x) (say x))", "(twice 3)"], None), ("no longer", ["(defn say [x] x)", "(defn twice [x] (say x) (say x))", "(twice 3)"], None),
          ("again", ["(defn say [x] (*println* x) x)", "(defn twice [x] (say x) (say x))", "(twice 3)"], 3), ("a macro becomes a function", ["(defmacro say [x] 5)", "(say (+ 1 2))"], None), ("and back", ["(defn say [x] x)", "(say (+ 1 2))"], None))
    M = ["(defmethod area [#circle r] (* 3 r))", "(area #circle 2)", "(defmethod area [#square s] (* s s))", "(area #square 3)", "(def q 1)"]
    edits(("methods", M, None), ("methods, no change", M, 0), ("other cell", M[:4] + ["(def q 2)"], 1), ("method edited", ["(defmethod area [#circle r] (* 4 r))"] + M[1:], None), ("method gone", M[:2] + M[3:], None), ("all gone", ["(area #circle 2)"], None),
          ("derive", ["(derive :cat :animal)", "(isa? :cat :animal)"], None), ("derive gone", ["(isa? :cat :animal)"], None))
    T = ["(defn sq [x] (* x x))", "(test (sq 3) 9)", "(test (sq 3) 10)", "(def n 1)"]
    edits(("tests", T, None), ("tests kept", T[:3] + ["(def n 2)"], 1), ("tests rerun", ["(defn sq [x] (+ x 7))"] + T[1:3] + ["(def n 2)"], 3))
    # files: read by a cell, read by a function, missing then there; a library
    put("data.txt", "one"); put("lib.lun", "(defn f [x] (+ x 1))\n")
    F = ['(def t (*slurp* "data.txt"))', "(count t)", '(defn rd [] (*slurp* "more.txt"))', "(try (rd) (catch e :none))", '(import "lib.lun" :as l)', "(l/f 1)", '(import "std/json" :as j)', "(j/write [1])", "(+ 1 1)"]
    edits(("files", F, None), ("files, no change", F, 0))
    n0 = ran()[1]; get("/version"); assert ran()[1] == n0, "rebuilt with nothing changed"
    put("data.txt", "three"); check("a file changed", 2)
    tick[0] += 1; os.utime(d + "/data.txt", (tick[0], tick[0])); check("a file touched", 1)
    put("more.txt", "x"); check("a file appeared", 1)
    put("lib.lun", "(defn f [x] (+ x 100))\n"); check("a library changed", 2)
    save(["1"] + F[4:6]); check("with a library kept", None); save(["1"]); check("library gone", 1 - 1); save(F[4:6]); check("library back", 2)
    # I/O runs again, and what depends on it only if it gave something else
    V = ["(def e (*getenv* \"HOME\"))", "(count e)"]
    edits(("I/O", V, 2), ("I/O again", V, 1))

    R = random.Random(seed)
    names = ["p", "q", "r", "s", "u"]
    def cell():
        n, o, k = R.choice(names), [R.choice(names) for _ in range(3)], R.randrange(12)
        return [f"(def {n} {R.randrange(4)})", f"(def {n} (+ 1 {o[0]}))", f"(defn f{n} [x] (+ x {o[0]}))", f"(def {n} (f{o[0]} {o[1]}))", f"(f{o[0]} 1)", f"[{o[0]} {o[1]}]",
                f"(defmacro m{n} [e] `(list {o[0]} ~e))", f"(m{o[0]} {o[1]})", f"(do (*println* {o[0]}) {o[1]})", f'(def {n} (count (*slurp* "{R.choice(["data", "more"])}.txt")))',
                f"(test {o[0]} {R.randrange(4)})", f"(defmethod g{n} [#t{R.choice('ab')} x] (+ x {o[0]}))" if R.random() < .3 else f"(try (g{o[0]} #ta 1) (catch e :no))"][k]
    cells = [cell() for _ in range(8)]
    for i in range(N):
        for _ in range(R.choice([1, 1, 1, 2, 3])):
            k = R.random()
            if k < .35 and cells: cells[R.randrange(len(cells))] = cell()
            elif k < .55 and len(cells) < 14: cells.insert(R.randrange(len(cells) + 1), cell())
            elif k < .75 and cells: cells.pop(R.randrange(len(cells)))
            elif k < .9 and len(cells) > 1: c = cells.pop(R.randrange(len(cells))); cells.insert(R.randrange(len(cells) + 1), c)
            else: put(R.choice(["data", "more"]) + ".txt", "x" * R.randrange(5))
        b0 = bad; save(cells); check(f"random edit {i}, seed {seed}:\n" + "\n".join(cells))
        if bad > 3: break
finally:
    srv.kill(); srv.wait()
if bad: sys.exit(1)
print("notebook-live: ok")
