# AoC 2020 day 15: the memory game; seen[x] is the turn x was last spoken (0 = never), 30M turns.
import sys

def play(start, n):
    k = len(start)
    seen = [0] * n
    for i in range(k - 1):
        seen[start[i]] = i + 1
    x = start[-1]
    for t in range(k, n):
        prev = seen[x]
        seen[x] = t
        x = 0 if prev == 0 else t - prev
    return x

def main():
    with open(sys.argv[1]) as f:
        start = [int(x) for x in f.read().strip().split(",")]
    print("part1", play(start, 2020))
    print("part2", play(start, 30000000))

main()
