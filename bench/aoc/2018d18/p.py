# AoC 2018 day 18: lumber collection automaton. Part 2 finds the cycle in the sequence of grids.
import sys

def step(w, h, g):
    out = []
    for i in range(w * h):
        y, x = divmod(i, w)
        tree = yard = 0
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                a = x + dx
                b = y + dy
                if (dx or dy) and 0 <= a < w and 0 <= b < h:
                    c = g[b * w + a]
                    if c == '|':
                        tree += 1
                    elif c == '#':
                        yard += 1
        c = g[i]
        if c == '.':
            out.append('|' if tree >= 3 else '.')
        elif c == '|':
            out.append('#' if yard >= 3 else '|')
        else:
            out.append('#' if yard >= 1 and tree >= 1 else '.')
    return "".join(out)

def value(g):
    return g.count('|') * g.count('#')

def main():
    with open(sys.argv[1]) as f:
        rows = f.read().strip().splitlines()
    w, h = len(rows[0]), len(rows)
    g = "".join(rows)
    target = 1000000000
    # seen: grid -> minute; stops at the first repeat
    gs = []
    seen = {}
    while g not in seen:
        seen[g] = len(gs)
        gs.append(g)
        g = step(w, h, g)
    start = seen[g]
    period = len(gs) - start
    print("part1", value(gs[10]))
    print("part2", value(gs[start + (target - start) % period]))

main()
