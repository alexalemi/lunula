#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    long n = 10000000, c = 0; char *v = malloc(n); memset(v, 1, n);
    for (long i = 2; i * i < n; i++) if (v[i]) for (long j = i * i; j < n; j += i) v[j] = 0;
    for (long i = 2; i < n; i++) c += v[i];
    printf("%ld\n", c); return 0;
}
