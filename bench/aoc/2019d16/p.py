# AoC 2019 day 16: Flawed Frequency Transmission; part 1 by prefix sums per phase, part 2 by in-place suffix sums on the tail.
import sys

def phase(v):
    n = len(v)
    pre = [0] * (n + 1)
    for j in range(n):
        pre[j + 1] = pre[j] + v[j]           # pre[j] = sum of v[0..j)
    out = []
    for i in range(n):
        m = i + 1
        # + on [m-1, 2m-1), - on [3m-1, 4m-1), period 4m
        acc = 0
        s = m - 1
        while s < n:
            acc += (pre[min(s + m, n)] - pre[s]) - (pre[min(s + 3 * m, n)] - pre[min(s + 2 * m, n)])
            s += 4 * m
        out.append(abs(acc) % 10)
    return out

def suffix_phase(v):
    s = 0
    for i in range(len(v) - 1, -1, -1):
        s = (s + v[i]) % 10
        v[i] = s

def main():
    with open(sys.argv[1]) as f:
        text = f.read().strip()
    digits = [int(c) for c in text]
    cnt = len(digits)
    offset = int(text[:7])
    n = 10000 * cnt
    tail = [digits[k % cnt] for k in range(offset, n)]
    d = digits
    for _ in range(100):
        d = phase(d)
    print("part1", "".join(map(str, d[:8])))
    for _ in range(100):
        suffix_phase(tail)
    print("part2", "".join(map(str, tail[:8])))

main()
