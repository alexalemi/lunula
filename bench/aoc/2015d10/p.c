// AoC 2015 day 10: look-and-say, 40 and 50 rounds, on an array of digits
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
static unsigned char *say(const unsigned char *ds, long n, long *outn) {
    unsigned char *o = malloc(2 * n + 2); long m = 0;
    for (long i = 0; i < n;) { long j = i; while (j < n && ds[j] == ds[i]) j++;
        o[m++] = (unsigned char)(j - i); o[m++] = ds[i]; i = j; }
    *outn = m; return o;
}
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = malloc(sz + 1); sz = fread(buf, 1, sz, f); fclose(f);
    unsigned char *ds = malloc(sz + 1); long n = 0;
    for (long i = 0; i < sz; i++) if (isdigit((unsigned char)buf[i])) ds[n++] = buf[i] - '0';
    for (int r = 0; r < 40; r++) { long m; unsigned char *o = say(ds, n, &m); free(ds); ds = o; n = m; }
    printf("part1 %ld\n", n);
    for (int r = 0; r < 10; r++) { long m; unsigned char *o = say(ds, n, &m); free(ds); ds = o; n = m; }
    printf("part2 %ld\n", n);
    return 0;
}
