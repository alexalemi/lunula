// AoC 2023 day 17: Clumsy Crucible. Dijkstra with a bucket queue (an array of stacks indexed by distance); a state is a cell and the axis it was entered along; each move turns and goes lo..hi steps.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int *a; int n, cap; } Bucket;
static Bucket *bk; static long bcap;
static int h, w; static unsigned char *grid;

static void push(long d, int s) {
    if (d >= bcap) {
        long nc = bcap ? bcap : 64;
        while (nc <= d) nc *= 2;
        bk = realloc(bk, nc * sizeof(Bucket));
        memset(bk + bcap, 0, (nc - bcap) * sizeof(Bucket));
        bcap = nc;
    }
    Bucket *b = &bk[d];
    if (b->n == b->cap) { b->cap = b->cap ? b->cap * 2 : 8; b->a = realloc(b->a, b->cap * sizeof(int)); }
    b->a[b->n++] = s;
}

static long least_heat(int lo, int hi) {
    char *done = calloc((size_t)h * w * 2, 1);
    bk = NULL; bcap = 0;
    push(0, 0); push(0, 1);
    for (long d = 0;; ) {
        if (d >= bcap || bk[d].n == 0) { d++; continue; }
        int s = bk[d].a[--bk[d].n];
        int axis = s & 1, cell = s >> 1, r = cell / w, c = cell % w;
        if (r == h - 1 && c == w - 1) return d;
        if (done[s]) continue;
        done[s] = 1;
        for (int sign = 1; sign >= -1; sign -= 2) {
            int dr = axis == 0 ? 0 : sign, dc = axis == 0 ? sign : 0, cost = 0;
            for (int k = 1; k <= hi; k++) {
                int r2 = r + k * dr, c2 = c + k * dc;
                if (r2 < 0 || r2 >= h || c2 < 0 || c2 >= w) break;
                cost += grid[r2 * w + c2];
                if (k >= lo) push(d + cost, (r2 * w + c2) * 2 + (1 - axis));
            }
        }
    }
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = malloc(len + 1); len = fread(buf, 1, len, f); buf[len] = 0; fclose(f);
    grid = malloc(len); h = 0; w = 0;
    char *p = buf;
    while (*p) {
        char *e = strchr(p, '\n'); if (!e) e = p + strlen(p);
        int l = e - p;
        if (l > 0) { w = l; for (int i = 0; i < l; i++) grid[h * w + i] = p[i] - '0'; h++; }
        p = *e ? e + 1 : e;
    }
    printf("part1 %ld\n", least_heat(1, 3));
    printf("part2 %ld\n", least_heat(4, 10));
    return 0;
}
