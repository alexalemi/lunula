#include <stdio.h>
int main(void) {
    long x = 1, s = 0;
    for (long i = 0; i < 30000000; i++) { x = (x * 75 + 74) % 65537; s += x; }
    printf("%ld\n", s); return 0;
}
