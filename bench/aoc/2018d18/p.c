// AoC 2018 day 18: lumber collection automaton. Part 2 finds the cycle in the sequence of grids.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int w, h;

static void step(const char *g, char *out) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int tree = 0, yard = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int a = x + dx, b = y + dy;
                    if ((dx == 0 && dy == 0) || a < 0 || a >= w || b < 0 || b >= h) continue;
                    char c = g[b * w + a];
                    if (c == '|') tree++; else if (c == '#') yard++;
                }
            char c = g[y * w + x];
            if (c == '.') c = tree >= 3 ? '|' : '.';
            else if (c == '|') c = yard >= 3 ? '#' : '|';
            else c = (yard >= 1 && tree >= 1) ? '#' : '.';
            out[y * w + x] = c;
        }
}

static long value(const char *g) {
    long t = 0, y = 0;
    for (int i = 0; i < w * h; i++) { if (g[i] == '|') t++; else if (g[i] == '#') y++; }
    return t * y;
}

static unsigned long hash(const char *g, int n) {
    unsigned long x = 1469598103934665603UL;
    for (int i = 0; i < n; i++) { x ^= (unsigned char)g[i]; x *= 1099511628211UL; }
    return x;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    static char buf[1 << 16];
    size_t len = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) len--;
    buf[len] = 0;
    char *g0 = malloc(len + 1);
    int rows = 0, n = 0;
    w = 0;
    for (char *p = buf; *p;) {
        char *e = strchr(p, '\n');
        int l = e ? (int)(e - p) : (int)strlen(p);
        if (l > 0 && p[l - 1] == '\r') l--;
        if (rows == 0) w = l;
        memcpy(g0 + n, p, l); n += l; rows++;
        p = e ? e + 1 : p + strlen(p);
    }
    h = rows;
    int sz = w * h;
    long cap = 1024, count = 0;
    char **gs = malloc(cap * sizeof *gs);
    long tcap = 4096;                       // open-addressing table of indices into gs (-1 = empty)
    long *tab = malloc(tcap * sizeof *tab);
    for (long i = 0; i < tcap; i++) tab[i] = -1;
    char *g = g0;
    long start;
    for (;;) {
        unsigned long hh = hash(g, sz) & (tcap - 1);
        long found = -1;
        while (tab[hh] >= 0) {
            if (memcmp(gs[tab[hh]], g, sz) == 0) { found = tab[hh]; break; }
            hh = (hh + 1) & (tcap - 1);
        }
        if (found >= 0) { start = found; break; }
        if (count == cap) { cap *= 2; gs = realloc(gs, cap * sizeof *gs); }
        gs[count] = g;
        tab[hh] = count++;
        if (count * 2 > tcap) {             // rehash
            long nc = tcap * 2;
            long *nt = malloc(nc * sizeof *nt);
            for (long i = 0; i < nc; i++) nt[i] = -1;
            for (long i = 0; i < count; i++) {
                unsigned long k = hash(gs[i], sz) & (nc - 1);
                while (nt[k] >= 0) k = (k + 1) & (nc - 1);
                nt[k] = i;
            }
            free(tab); tab = nt; tcap = nc;
        }
        char *ng = malloc(sz);
        step(g, ng);
        g = ng;
    }
    long period = count - start;
    long target = 1000000000;
    printf("part1 %ld\n", value(gs[10]));
    printf("part2 %ld\n", value(gs[start + (target - start) % period]));
    return 0;
}
