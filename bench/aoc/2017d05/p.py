# AoC 2017 day 5: jumps through a list of offsets, changed in place as it goes.
import sys

def steps(jumps, change):
    js = list(jumps)
    n = len(js)
    pc = 0
    cnt = 0
    while 0 <= pc < n:
        o = js[pc]
        js[pc] = change(o)
        pc += o
        cnt += 1
    return cnt

def main():
    with open(sys.argv[1]) as f:
        jumps = [int(l) for l in f.read().strip().split("\n")]
    print("part1", steps(jumps, lambda o: o + 1))
    print("part2", steps(jumps, lambda o: o - 1 if o >= 3 else o + 1))

main()
