// AoC 2020 day 23: crab cups. Successor array (next[c] = cup after c); 10M moves over 1M cups.
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

static int *play(const int *cups, int n, int total, long moves) {
    int *succ = calloc(total + 1, sizeof(int));
    #define ALL(i) ((i) < n ? cups[i] : (i) + 1)
    for (int i = 0; i < total; i++) succ[ALL(i)] = ALL((i + 1) % total);
    int cur = cups[0];
    for (long k = 0; k < moves; k++) {
        int a = succ[cur], b = succ[a], c = succ[b];
        int d = cur - 1;
        for (;;) {
            if (d == 0) d = total;
            if (d == a || d == b || d == c) d--; else break;
        }
        int after_c = succ[c], after_dest = succ[d];
        succ[cur] = after_c; succ[c] = after_dest; succ[d] = a;
        cur = after_c;
    }
    return succ;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    char buf[4096]; size_t len = fread(buf, 1, sizeof buf - 1, f); fclose(f);
    int cups[64], n = 0;
    for (size_t i = 0; i < len; i++) if (isdigit((unsigned char)buf[i])) cups[n++] = buf[i] - '0';
    int *s1 = play(cups, n, 9, 100);
    int *s2 = play(cups, n, 1000000, 10000000L);
    printf("part1 ");
    for (int c = s1[1]; c != 1; c = s1[c]) putchar('0' + c);
    printf("\npart2 %lld\n", (long long)s2[1] * s2[s2[1]]);
    return 0;
}
