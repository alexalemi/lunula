// AoC 2017 day 15: two generators; count pairs whose low 16 bits agree.
#include <stdio.h>
#include <stdint.h>
#include <ctype.h>
static uint64_t gen(uint64_t x, uint64_t f) { return x * f % 2147483647; }
static uint64_t gen_multiple(uint64_t x, uint64_t f, uint64_t m) { do x = gen(x, f); while (x % m); return x; }
static long judge(uint64_t a, uint64_t b, long n, int part2) {
  long hits = 0;
  for (long i = 0; i < n; i++) {
    if (part2) { a = gen_multiple(a, 16807, 4); b = gen_multiple(b, 48271, 8); }
    else { a = gen(a, 16807); b = gen(b, 48271); }
    if ((a & 0xffff) == (b & 0xffff)) hits++;
  }
  return hits;
}
int main(int argc, char **argv) {
  FILE *f = fopen(argv[1], "r"); uint64_t v[2]; int k = 0, c; uint64_t x = 0; int in = 0;
  while ((c = fgetc(f)) != EOF && k < 2) { if (isdigit(c)) { x = x * 10 + (c - '0'); in = 1; } else if (in) { v[k++] = x; x = 0; in = 0; } }
  if (in && k < 2) v[k++] = x;
  printf("part1 %ld\n", judge(v[0], v[1], 40000000, 0));
  printf("part2 %ld\n", judge(v[0], v[1], 5000000, 1));
}
