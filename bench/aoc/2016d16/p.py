# AoC 2016 day 16: dragon curve data and its checksum, as a list of 0/1 grown by doubling.
import sys

def dragon(a):  # a, 0, then a reversed and flipped
    return a + [0] + [1 - x for x in reversed(a)]

def fill(a, n):
    while len(a) < n:
        a = dragon(a)
    return a[:n]

def checksum(v):
    n = len(v)
    chunk = 1
    while (n // chunk) % 2 == 0:
        chunk *= 2
    return "".join("1" if sum(v[k * chunk:(k + 1) * chunk]) % 2 == 0 else "0" for k in range(n // chunk))

def main():
    with open(sys.argv[1]) as f:
        a = [int(c) for c in f.read().strip()]
    print("part1", checksum(fill(a, 272)))
    print("part2", checksum(fill(a, 35651584)))

main()
