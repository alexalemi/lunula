// AoC 2016 day 12: assembunny. Registers a b c d; an operand is a register index or a number.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int op; int xr, yr; long long x, y; } Ins; // op: 0 cpy 1 inc 2 dec 3 jnz; xr/yr: 1 if register
static void operand(const char *s, int *isr, long long *v) {
    if (strlen(s) == 1 && s[0] >= 'a' && s[0] <= 'd') { *isr = 1; *v = s[0] - 'a'; }
    else { *isr = 0; *v = atoll(s); }
}
static long long run(Ins *p, int n, long long *r) {
    int pc = 0;
    while (pc < n) {
        Ins *i = &p[pc];
        long long xv = i->xr ? r[i->x] : i->x;
        switch (i->op) {
        case 0: r[i->y] = xv; pc++; break;
        case 1: r[i->x]++; pc++; break;
        case 2: r[i->x]--; pc++; break;
        default: pc += xv == 0 ? 1 : (int)(i->yr ? r[i->y] : i->y); break;
        }
    }
    return r[0];
}
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "r"); char line[256]; Ins *p = malloc(sizeof(Ins) * 1024); int n = 0;
    while (fgets(line, sizeof line, f)) {
        char a[32], b[32], c[32]; int k = sscanf(line, "%31s %31s %31s", a, b, c);
        if (k < 2) continue;
        Ins *i = &p[n++]; memset(i, 0, sizeof *i);
        operand(b, &i->xr, &i->x);
        if (!strcmp(a, "cpy")) { i->op = 0; operand(c, &i->yr, &i->y); }
        else if (!strcmp(a, "inc")) i->op = 1;
        else if (!strcmp(a, "dec")) i->op = 2;
        else { i->op = 3; operand(c, &i->yr, &i->y); }
    }
    fclose(f);
    long long r1[4] = {0, 0, 0, 0}, r2[4] = {0, 0, 1, 0};
    printf("part1 %lld\n", run(p, n, r1));
    printf("part2 %lld\n", run(p, n, r2));
    return 0;
}
