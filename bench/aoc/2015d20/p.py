# AoC 2015 day 20: first house with at least N presents, by a sieve over the elves
import sys

def sieve(limit, per, max_visits):
    houses = [0] * (limit + 1)
    for e in range(1, limit + 1):
        last = min(limit, e * max_visits)
        add = per * e
        for h in range(e, last + 1, e):
            houses[h] += add
    return houses

def first_house(houses, target):
    h = 1
    while houses[h] < target:
        h += 1
    return h

with open(sys.argv[1]) as f:
    target = int(f.read().strip())
limit = target // 10
print("part1", first_house(sieve(limit, 10, limit), target))
print("part2", first_house(sieve(limit, 11, 50), target))
