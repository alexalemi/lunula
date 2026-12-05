# AoC 2016 day 12: assembunny. Registers a b c d; an operand is a register index or a number.
import sys
REGS = {"a": 0, "b": 1, "c": 2, "d": 3}

def operand(s):
    return (True, REGS[s]) if s in REGS else (False, int(s))

def parse(l):
    op, *args = l.split(" ")
    return (op, *[operand(a) for a in args])

def run(prog, r):
    n = len(prog)
    r = list(r)
    pc = 0
    while pc < n:
        ins = prog[pc]
        op = ins[0]
        if op == "cpy":
            k, x = ins[1]
            r[ins[2][1]] = r[x] if k else x
            pc += 1
        elif op == "inc":
            r[ins[1][1]] += 1
            pc += 1
        elif op == "dec":
            r[ins[1][1]] -= 1
            pc += 1
        else:
            k, x = ins[1]
            if (r[x] if k else x) == 0:
                pc += 1
            else:
                k, y = ins[2]
                pc += r[y] if k else y
    return r

with open(sys.argv[1]) as f:
    prog = [parse(l) for l in f.read().strip().splitlines()]
print("part1", run(prog, [0, 0, 0, 0])[0])
print("part2", run(prog, [0, 0, 1, 0])[0])
