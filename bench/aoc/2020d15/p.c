// AoC 2020 day 15: the memory game; seen[x] is the turn x was last spoken (0 = never), 30M turns.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long play(const long *start, int k, long n) {
    int *seen = calloc(n, sizeof(int));
    for (int i = 0; i < k - 1; i++) seen[start[i]] = i + 1;
    long t = k, x = start[k - 1];
    while (t != n) {
        long prev = seen[x];
        seen[x] = (int)t;
        x = prev == 0 ? 0 : t - prev;
        t++;
    }
    free(seen);
    return x;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    char buf[4096];
    size_t len = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[len] = 0;
    long start[256]; int k = 0;
    char *p = buf;
    while (*p) {
        while (*p && (*p < '0' || *p > '9')) p++;
        if (!*p) break;
        start[k++] = strtol(p, &p, 10);
    }
    printf("part1 %ld\n", play(start, k, 2020));
    printf("part2 %ld\n", play(start, k, 30000000));
    return 0;
}
