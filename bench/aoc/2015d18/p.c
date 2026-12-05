// AoC 2015 day 18: Game of Life on a 100x100 grid, a flat array of 0/1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define N 100
static void step(const int *g, int *o) {
    for (int i = 0; i < N * N; i++) {
        int r = i / N, c = i % N, n = 0;
        for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
            if (dr == 0 && dc == 0) continue;
            int rr = r + dr, cc = c + dc;
            if (rr >= 0 && rr < N && cc >= 0 && cc < N) n += g[rr * N + cc];
        }
        o[i] = (n == 3 || (n == 2 && g[i] == 1)) ? 1 : 0;
    }
}
static void stuck(int *g) { g[0] = g[N-1] = g[N*(N-1)] = g[N*N-1] = 1; }
static int total(const int *g) { int s = 0; for (int i = 0; i < N * N; i++) s += g[i]; return s; }
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb"); int g[N*N], t[N*N], g2[N*N]; int k = 0, ch;
    while ((ch = fgetc(f)) != EOF && k < N * N) { if (ch == '\n' || ch == '\r') continue; g[k++] = ch == '#'; }
    fclose(f);
    memcpy(g2, g, sizeof g);
    for (int i = 0; i < 100; i++) { step(g, t); memcpy(g, t, sizeof g); }
    printf("part1 %d\n", total(g));
    stuck(g2);
    for (int i = 0; i < 100; i++) { step(g2, t); memcpy(g2, t, sizeof g2); stuck(g2); }
    printf("part2 %d\n", total(g2));
    return 0;
}
