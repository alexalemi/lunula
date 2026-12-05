# AoC 2020 day 23: crab cups. Successor list (next[c] = cup after c); 10M moves over 1M cups.
import sys

def play(cups, total, moves):
    n = len(cups)
    allc = cups + list(range(n + 1, total + 1))
    succ = [0] * (total + 1)
    for i in range(total):
        succ[allc[i]] = allc[(i + 1) % total]
    cur = cups[0]
    for _ in range(moves):
        a = succ[cur]; b = succ[a]; c = succ[b]
        d = cur - 1
        while True:
            if d == 0:
                d = total
            if d == a or d == b or d == c:
                d -= 1
            else:
                break
        after_c = succ[c]; after_dest = succ[d]
        succ[cur] = after_c; succ[c] = after_dest; succ[d] = a
        cur = after_c
    return succ

def main():
    cups = [int(ch) for ch in open(sys.argv[1]).read().strip()]
    s1 = play(cups, 9, 100)
    s2 = play(cups, 1000000, 10000000)
    out = []
    c = s1[1]
    while c != 1:
        out.append(str(c)); c = s1[c]
    print("part1", "".join(out))
    print("part2", s2[1] * s2[s2[1]])

main()
