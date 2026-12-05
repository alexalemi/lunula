# AoC 2018 day 14: the recipe scoreboard, a bytearray of digits grown until the answer appears (tens of millions for part 2).
import sys

def ends_with(board, pat, at):      # does pat occur in board ending just before index at?
    n = len(pat)
    s = at - n
    if s < 0:
        return False
    for i in range(n):
        if board[s + i] != pat[i]:
            return False
    return True

def run_until(done):                # grows the board until done(board) gives a value
    board = bytearray([3, 7])
    a, b = 0, 1
    while True:
        ra = board[a]
        rb = board[b]
        t = ra + rb
        if t >= 10:
            board.append(1)
            board.append(t - 10)
        else:
            board.append(t)
        n = len(board)
        r = done(board)
        if r is not None:
            return r
        a = (a + ra + 1) % n
        b = (b + rb + 1) % n

def main():
    with open(sys.argv[1]) as f:
        s = f.read().strip()
    n = int(s)
    pat = [int(c) for c in s]
    plen = len(pat)

    def d1(b):
        if len(b) >= n + 10:
            return "".join(map(str, b[n:n + 10]))

    def d2(b):
        c = len(b)
        if ends_with(b, pat, c):
            return c - plen
        if ends_with(b, pat, c - 1):
            return c - 1 - plen

    print("part1", run_until(d1))
    print("part2", run_until(d2))

main()
