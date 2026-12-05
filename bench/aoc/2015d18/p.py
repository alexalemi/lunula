# AoC 2015 day 18: Game of Life on a 100x100 grid, a flat list of 0/1
import sys
N = 100
DELTAS = [(dr, dc) for dr in (-1, 0, 1) for dc in (-1, 0, 1) if (dr, dc) != (0, 0)]

def step(g):
    out = [0] * (N * N)
    for i in range(N * N):
        r, c = divmod(i, N)
        n = 0
        for dr, dc in DELTAS:
            rr = r + dr; cc = c + dc
            if 0 <= rr < N and 0 <= cc < N:
                n += g[rr * N + cc]
        out[i] = 1 if (n == 3 or (n == 2 and g[i] == 1)) else 0
    return out

CORNERS = [0, N - 1, N * (N - 1), N * N - 1]
def stuck(g):
    g = list(g)
    for c in CORNERS:
        g[c] = 1
    return g

def run(g, f):
    for _ in range(100):
        g = f(g)
    return g

with open(sys.argv[1]) as f:
    text = "".join(f.read().strip().splitlines())
g = [1 if ch == "#" else 0 for ch in text]
print("part1", sum(run(g, step)))
print("part2", sum(run(stuck(g), lambda x: stuck(step(x)))))
