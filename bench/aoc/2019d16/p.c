// AoC 2019 day 16: Flawed Frequency Transmission; part 1 by prefix sums per phase, part 2 by in-place suffix sums on the tail.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline long imin(long a, long b) { return a < b ? a : b; }

static void phase(int *v, long n, long *pre, int *out) {
    pre[0] = 0;
    for (long j = 0; j < n; j++) pre[j + 1] = pre[j] + v[j];     // pre[j] = sum of v[0..j)
    for (long i = 0; i < n; i++) {
        long m = i + 1, acc = 0;
        // + on [m-1, 2m-1), - on [3m-1, 4m-1), period 4m
        for (long s = m - 1; s < n; s += 4 * m)
            acc += (pre[imin(s + m, n)] - pre[s]) - (pre[imin(s + 3 * m, n)] - pre[imin(s + 2 * m, n)]);
        if (acc < 0) acc = -acc;
        out[i] = (int)(acc % 10);
    }
}

static void suffix_phase(int *v, long n) {
    long s = 0;
    for (long i = n - 1; i >= 0; i--) { s = (s + v[i]) % 10; v[i] = (int)s; }
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    static char buf[1 << 20];
    size_t len = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) len--;
    buf[len] = 0;
    long cnt = (long)len;
    int *digits = malloc(cnt * sizeof(int));
    for (long i = 0; i < cnt; i++) digits[i] = buf[i] - '0';
    long offset = 0;
    for (int i = 0; i < 7; i++) offset = offset * 10 + (buf[i] - '0');
    long n = 10000 * cnt;
    long tn = n - offset;
    int *tail = malloc((tn > 0 ? tn : 1) * sizeof(int));
    for (long k = 0; k < tn; k++) tail[k] = digits[(offset + k) % cnt];

    long *pre = malloc((cnt + 1) * sizeof(long));
    int *tmp = malloc(cnt * sizeof(int));
    for (int r = 0; r < 100; r++) {
        phase(digits, cnt, pre, tmp);
        int *t = digits; digits = tmp; tmp = t;
    }
    printf("part1 ");
    for (int i = 0; i < 8 && i < cnt; i++) putchar('0' + digits[i]);
    putchar('\n');
    for (int r = 0; r < 100; r++) suffix_phase(tail, tn);
    printf("part2 ");
    for (int i = 0; i < 8 && i < tn; i++) putchar('0' + tail[i]);
    putchar('\n');
    return 0;
}
