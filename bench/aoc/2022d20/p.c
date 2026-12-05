// AoC 2022 day 20: mixing a circular list. ring holds original indices in current order; each move finds the index, cuts it out and puts it back.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n;
static long long *nums;

static void mix(int *ring) {
    for (int i = 0; i < n; i++) {
        int p = 0;
        while (ring[p] != i) p++;
        long long m = n - 1;
        long long q = ((p + nums[i]) % m + m) % m;
        if (q > p) memmove(ring + p, ring + p + 1, (q - p) * sizeof(int));
        else if (q < p) memmove(ring + q + 1, ring + q, (p - q) * sizeof(int));
        ring[q] = i;
    }
}

static long long coords(const long long *v, const int *ring) {
    int z = 0;
    while (v[ring[z]] != 0) z++;
    long long s = 0;
    for (int k = 1000; k <= 3000; k += 1000) s += v[ring[(z + k) % n]];
    return s;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = malloc(len + 1); len = fread(buf, 1, len, f); buf[len] = 0; fclose(f);
    nums = malloc(sizeof(long long) * (len / 2 + 1));
    n = 0;
    char *p = buf, *e;
    for (;;) {
        long long x = strtoll(p, &e, 10);
        if (e == p) break;
        nums[n++] = x; p = e;
    }
    long long *big = malloc(sizeof(long long) * n);
    for (int i = 0; i < n; i++) big[i] = nums[i] * 811589153LL;
    int *ring = malloc(sizeof(int) * n);
    for (int i = 0; i < n; i++) ring[i] = i;
    mix(ring);
    printf("part1 %lld\n", coords(nums, ring));
    for (int i = 0; i < n; i++) ring[i] = i;
    long long *save = nums; nums = big;
    for (int r = 0; r < 10; r++) mix(ring);
    printf("part2 %lld\n", coords(big, ring));
    (void)save;
    return 0;
}
