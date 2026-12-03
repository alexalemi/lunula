#!/usr/bin/env python3
"""thaw must refuse damaged bytes, not crash: mutate a frozen paused program, fix the checksum, thaw under ASan."""
import os, random, subprocess, sys, tempfile
seed, n = int(sys.argv[1]), int(sys.argv[2]); random.seed(seed)
d = tempfile.mkdtemp(); src = f'{d}/a.bin'
subprocess.run(['./lunula', '-e', '(defop yield [x]) (def p (handle ((fn again [i] (if (< i 3) (do (yield i) (again (+ i 1))) :done)) 0) (yield [x] k [x k])))'
                f' (io :write-file "{src}" (freeze [p {{:a [1 2.5 "s"]}} (fn [x] (+ x 1)) #t [1] (lazy 1) (world)]))'], check=True, capture_output=True)
b = open(src, 'rb').read()[:-8]
def fnv(x):
    h = 0xcbf29ce484222325
    for c in x: h = ((h ^ c) * 0x100000001b3) & (2**64 - 1)
    return h
for t in range(n):
    x = bytearray(b)
    for _ in range(random.randint(1, 4)):
        i = random.randrange(4, len(x)); x[i] = random.randrange(256) if random.random() < .7 else x[i] ^ 1 << random.randrange(8)
    if random.random() < .2: x = x[:random.randrange(4, len(x))]
    x = bytes(x) + fnv(x).to_bytes(8, 'little'); f = f'{d}/m.bin'; open(f, 'wb').write(x)
    r = subprocess.run(['./lunula-asan', '-e', f'(println io (try (count (pr-str (thaw (io :read-file "{f}")))) (catch e (e :error))))'],
                       capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'), timeout=30)
    if r.returncode or 'runtime error' in r.stderr:
        open(f'{d}/crash.bin', 'wb').write(x); sys.exit(f'thaw crashed on {d}/crash.bin:\n{r.stderr[:2000]}')
print(f'thaw {seed}: ok')
