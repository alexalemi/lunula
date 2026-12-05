// AoC 2015 day 20: first house with at least N presents, by a sieve over the elves
#include <stdio.h>
#include <stdlib.h>
static long long *sieve(long limit, long per, long maxv) {
    long long *h = calloc(limit + 1, sizeof *h);
    for (long e = 1; e <= limit; e++) {
        long last = e * maxv; if (last > limit || last / maxv != e) last = limit;
        for (long x = e; x <= last; x += e) h[x] += per * e;
    }
    return h;
}
static long first_house(const long long *h, long long target) {
    long x = 1; while (h[x] < target) x++; return x;
}
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "r"); long long target; fscanf(f, "%lld", &target); fclose(f);
    long limit = target / 10;
    long long *a = sieve(limit, 10, limit); printf("part1 %ld\n", first_house(a, target)); free(a);
    long long *b = sieve(limit, 11, 50); printf("part2 %ld\n", first_house(b, target)); free(b);
    return 0;
}
