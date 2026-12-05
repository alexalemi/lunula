# AoC 2017 day 22: a virus walking an infinite grid. The grid is a dict of (x, y) to state.
import sys

CLEAN, WEAKENED, INFECTED, FLAGGED = 0, 1, 2, 3
TURNS = {CLEAN: 3, WEAKENED: 0, INFECTED: 1, FLAGGED: 2}    # how many right turns
DIRS = [(0, -1), (1, 0), (0, 1), (-1, 0)]                    # up right down left

def bursts(grid, n, next_state):
    grid = dict(grid)
    x = y = d = infections = 0
    for _ in range(n):
        s = grid.get((x, y), CLEAN)
        d = (d + TURNS[s]) % 4
        s2 = next_state[s]
        grid[(x, y)] = s2
        dx, dy = DIRS[d]
        x += dx
        y += dy
        if s2 == INFECTED:
            infections += 1
    return infections

def main():
    with open(sys.argv[1]) as f:
        rows = f.read().strip().split("\n")
    h = len(rows) // 2
    grid = {(x - h, y - h): INFECTED for y in range(len(rows)) for x in range(len(rows[y])) if rows[y][x] == "#"}
    print("part1", bursts(grid, 10000, {CLEAN: INFECTED, INFECTED: CLEAN}))
    print("part2", bursts(grid, 10000000, {CLEAN: WEAKENED, WEAKENED: INFECTED, INFECTED: FLAGGED, FLAGGED: CLEAN}))

main()
