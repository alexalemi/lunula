# AoC 2024 day 6: the guard's walk; part 2 puts an obstacle on each visited cell and looks for a loop. Positions are ints into the text (row stride w+1); loop detection remembers states only at turns.
import sys

def walk(text, n, start, steps, extra):
    p = start; d = 0; turns = set()
    visited = {start} if extra is None else None
    while True:
        nxt = p + steps[d]
        ch = "\n" if (nxt < 0 or nxt >= n) else text[nxt]
        if ch == "\n":
            return False, visited
        if ch == "#" or nxt == extra:
            key = p * 4 + d
            if key in turns:
                return True, None
            turns.add(key)
            d = (d + 1) % 4
        else:
            p = nxt
            if visited is not None:
                visited.add(nxt)

def main():
    text = open(sys.argv[1]).read()
    n = len(text)
    w = text.index("\n")
    start = text.index("^")
    steps = [-(w + 1), 1, w + 1, -1]
    _, visited = walk(text, n, start, steps, None)
    print("part1", len(visited))
    visited.discard(start)
    print("part2", sum(1 for p in visited if walk(text, n, start, steps, p)[0]))

main()
