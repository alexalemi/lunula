// AoC 2017 day 5: jumps through an array of offsets, changed in place as it goes.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static long steps(const int *jumps, long n, int part2) {
  int *js = malloc(n * sizeof(int)); memcpy(js, jumps, n * sizeof(int));
  long pc = 0, cnt = 0;
  while (pc >= 0 && pc < n) {
    int o = js[pc];
    js[pc] = (part2 && o >= 3) ? o - 1 : o + 1;
    pc += o; cnt++;
  }
  free(js);
  return cnt;
}
int main(int argc, char **argv) {
  FILE *f = fopen(argv[1], "r"); long cap = 1024, n = 0; int *a = malloc(cap * sizeof(int)); int v;
  while (fscanf(f, "%d", &v) == 1) { if (n == cap) a = realloc(a, (cap *= 2) * sizeof(int)); a[n++] = v; }
  printf("part1 %ld\n", steps(a, n, 0));
  printf("part2 %ld\n", steps(a, n, 1));
}
