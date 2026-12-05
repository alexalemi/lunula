# AoC 2023 day 17: Clumsy Crucible. Dijkstra with a bucket queue (a dict from distance to a list of states); a state is a cell and the axis it was entered along; each move turns and goes lo..hi steps.
import sys

def least_heat(grid, lo, hi):
    h = len(grid); w = len(grid[0])
    done = bytearray(h * w * 2)
    buckets = {0: [0, 1]}
    d = 0
    while True:
        bucket = buckets.get(d)
        if not bucket:
            buckets.pop(d, None)
            d += 1
            continue
        s = bucket.pop()
        axis = s & 1
        cell = s >> 1
        r, c = divmod(cell, w)
        if r == h - 1 and c == w - 1:
            return d
        if done[s]:
            continue
        done[s] = 1
        for sign in (1, -1):
            dr, dc = (0, sign) if axis == 0 else (sign, 0)
            cost = 0
            for k in range(1, hi + 1):
                r2 = r + k * dr; c2 = c + k * dc
                if r2 < 0 or r2 >= h or c2 < 0 or c2 >= w:
                    break
                cost += grid[r2][c2]
                if k >= lo:
                    nd = d + cost
                    t = (r2 * w + c2) * 2 + (1 - axis)
                    if nd in buckets:
                        buckets[nd].append(t)
                    else:
                        buckets[nd] = [t]

def main():
    grid = [[int(ch) for ch in l] for l in open(sys.argv[1]).read().splitlines() if l.strip()]
    print("part1", least_heat(grid, 1, 3))
    print("part2", least_heat(grid, 4, 10))

main()
