// AoC 2016 day 16: dragon curve data and its checksum, as an array of 0/1 grown in place.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char *dragon(unsigned char *a, long n) { // a, 0, then a reversed and flipped
  a = realloc(a, 2 * n + 1);
  a[n] = 0;
  for (long i = n - 1, j = n + 1; i >= 0; i--, j++) a[j] = 1 - a[i];
  return a;
}
static void checksum(const unsigned char *v, long n) {
  long chunk = 1;
  while (((n / chunk) & 1) == 0) chunk *= 2;
  long cnt = n / chunk;
  char *out = malloc(cnt + 1);
  for (long k = 0; k < cnt; k++) {
    long s = 0;
    for (long i = k * chunk; i < (k + 1) * chunk; i++) s += v[i];
    out[k] = (s % 2 == 0) ? '1' : '0';
  }
  out[cnt] = 0;
  puts(out);
  free(out);
}
static void run(const unsigned char *init, long n0, long len, const char *label) {
  unsigned char *a = malloc(n0); memcpy(a, init, n0);
  long n = n0;
  while (n < len) { a = dragon(a, n); n = 2 * n + 1; }
  printf("%s ", label);
  checksum(a, len);
  free(a);
}
int main(int argc, char **argv) {
  FILE *f = fopen(argv[1], "r"); unsigned char init[4096]; long n = 0; int c;
  while ((c = fgetc(f)) != EOF) if (c == '0' || c == '1') init[n++] = c - '0';
  run(init, n, 272, "part1");
  run(init, n, 35651584, "part2");
}
