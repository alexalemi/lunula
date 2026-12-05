# AoC 2015 day 10: look-and-say, 40 and 50 rounds, on a list of digits
import sys
from itertools import groupby

def say(ds):
    out = []
    for d, g in groupby(ds):
        out.append(sum(1 for _ in g))
        out.append(d)
    return out

def rounds(ds, n):
    for _ in range(n):
        ds = say(ds)
    return ds

with open(sys.argv[1]) as f:
    start = [int(c) for c in f.read().strip()]
d40 = rounds(start, 40)
print("part1", len(d40))
print("part2", len(rounds(d40, 10)))
