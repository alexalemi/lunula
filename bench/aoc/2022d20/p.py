# AoC 2022 day 20: mixing a circular list. ring holds original indices in current order; each move finds the index, cuts it out and puts it back.
import sys

def mix(nums, ring):
    n = len(nums)
    for i in range(n):
        p = ring.index(i)
        del ring[p]
        ring.insert((p + nums[i]) % (n - 1), i)

def coords(nums, ring):
    vals = [nums[i] for i in ring]
    z = vals.index(0)
    n = len(nums)
    return sum(vals[(z + k) % n] for k in (1000, 2000, 3000))

def main():
    nums = [int(l) for l in open(sys.argv[1]).read().splitlines() if l.strip()]
    n = len(nums)
    big = [x * 811589153 for x in nums]
    ring = list(range(n))
    mix(nums, ring)
    print("part1", coords(nums, ring))
    ring = list(range(n))
    for _ in range(10):
        mix(big, ring)
    print("part2", coords(big, ring))

main()
