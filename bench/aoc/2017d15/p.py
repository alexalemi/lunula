# AoC 2017 day 15: two generators; count pairs whose low 16 bits agree.
import re, sys

def gen(x, f):
    return x * f % 2147483647

def gen_multiple(x, f, m):
    y = gen(x, f)
    while y % m:
        y = gen(y, f)
    return y

def judge(a, b, n, step_a, step_b):
    hits = 0
    for _ in range(n):
        a = step_a(a)
        b = step_b(b)
        if a & 0xffff == b & 0xffff:
            hits += 1
    return hits

def main():
    with open(sys.argv[1]) as f:
        a, b = [int(x) for x in re.findall(r"\d+", f.read())][:2]
    print("part1", judge(a, b, 40000000, lambda x: gen(x, 16807), lambda x: gen(x, 48271)))
    print("part2", judge(a, b, 5000000, lambda x: gen_multiple(x, 16807, 4), lambda x: gen_multiple(x, 48271, 8)))

main()
