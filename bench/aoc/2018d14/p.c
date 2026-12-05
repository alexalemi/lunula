// AoC 2018 day 14: the recipe scoreboard, a byte array of digits grown until the answer appears (tens of millions for part 2).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *board;
static long cap, cnt;
static unsigned char pat[64];
static long plen, N;

static int ends_with(long at) {
    long s = at - plen;
    if (s < 0) return 0;
    for (long i = 0; i < plen; i++) if (board[s + i] != pat[i]) return 0;
    return 1;
}

static void push(int d) {
    if (cnt == cap) { cap *= 2; board = realloc(board, cap); }
    board[cnt++] = (unsigned char)d;
}

// part 1: prints the ten digits after N; part 2: returns the count of recipes before the pattern
static long run_until(int part) {
    cap = 1 << 16;
    board = malloc(cap);
    cnt = 0;
    push(3); push(7);
    long a = 0, b = 1;
    for (;;) {
        int ra = board[a], rb = board[b], t = ra + rb;
        if (t >= 10) { push(1); push(t - 10); } else push(t);
        long n = cnt;
        if (part == 1) {
            if (n >= N + 10) {
                printf("part1 ");
                for (long i = N; i < N + 10; i++) putchar('0' + board[i]);
                putchar('\n');
                free(board);
                return 0;
            }
        } else {
            long r = -1;
            if (ends_with(n)) r = n - plen;
            else if (ends_with(n - 1)) r = n - 1 - plen;
            if (r >= 0) { free(board); return r; }
        }
        a = (a + ra + 1) % n;
        b = (b + rb + 1) % n;
    }
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    char buf[256];
    size_t len = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[len] = 0;
    char *s = buf;
    while (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\r' || e[-1] == '\t')) e--;
    *e = 0;
    N = atol(s);
    plen = e - s;
    for (long i = 0; i < plen; i++) pat[i] = s[i] - '0';
    run_until(1);
    printf("part2 %ld\n", run_until(2));
    return 0;
}
