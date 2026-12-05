// AoC 2017 day 22: a virus walking an infinite grid. The grid is a hash map of (x, y) to state.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
enum { CLEAN, WEAKENED, INFECTED, FLAGGED };
static const int turns[4] = {3, 0, 1, 2};   // how many right turns
static const int dx[4] = {0, 1, 0, -1}, dy[4] = {-1, 0, 1, 0};   // up right down left
#define EMPTY (~0ULL)   // pack() never yields this: coordinates are offset to stay positive
typedef struct { uint64_t key; int st; } Slot;
typedef struct { Slot *s; size_t mask; size_t count; } Grid;
static uint64_t pack(int x, int y) { return ((uint64_t)(uint32_t)(x + (1 << 20)) << 32) | (uint32_t)(y + (1 << 20)); }
static Grid *grid_new(size_t cap) {
  Grid *g = malloc(sizeof *g); g->s = malloc(cap * sizeof(Slot)); g->mask = cap - 1; g->count = 0;
  for (size_t i = 0; i < cap; i++) g->s[i].key = EMPTY;
  return g;
}
static Slot *find(Grid *g, uint64_t k) {
  size_t i = (k * 0x9E3779B97F4A7C15ULL) >> 20 & g->mask;
  while (g->s[i].key != EMPTY && g->s[i].key != k) i = (i + 1) & g->mask;
  return &g->s[i];
}
static void grid_free(Grid *g) { free(g->s); free(g); }
static Grid *grid_resize(Grid *g) {
  Grid *n = grid_new((g->mask + 1) * 2);
  for (size_t i = 0; i <= g->mask; i++) if (g->s[i].key != EMPTY) { Slot *t = find(n, g->s[i].key); *t = g->s[i]; n->count++; }
  grid_free(g); return n;
}
static void put(Grid **gp, uint64_t k, int st) {
  Slot *t = find(*gp, k);
  if (t->key == EMPTY) {
    if (((*gp)->count + 1) * 2 > (*gp)->mask + 1) { *gp = grid_resize(*gp); t = find(*gp, k); }
    t->key = k; (*gp)->count++;
  }
  t->st = st;
}
static long bursts(Grid *init, long n, const int *next) {
  Grid *g = grid_new(init->mask + 1);
  for (size_t i = 0; i <= init->mask; i++) if (init->s[i].key != EMPTY) put(&g, init->s[i].key, init->s[i].st);
  int x = 0, y = 0, d = 0; long infections = 0;
  for (long i = 0; i < n; i++) {
    uint64_t k = pack(x, y);
    Slot *t = find(g, k);
    int s = t->key == EMPTY ? CLEAN : t->st;
    d = (d + turns[s]) % 4;
    int s2 = next[s];
    if (t->key == EMPTY) put(&g, k, s2); else t->st = s2;
    x += dx[d]; y += dy[d];
    if (s2 == INFECTED) infections++;
  }
  grid_free(g);
  return infections;
}
int main(int argc, char **argv) {
  FILE *f = fopen(argv[1], "r"); size_t cap = 1 << 20, len = 0; char *buf = malloc(cap); size_t r;
  while ((r = fread(buf + len, 1, cap - len, f)) > 0) { len += r; if (len == cap) buf = realloc(buf, cap *= 2); }
  while (len && (buf[len - 1] == '\n' || buf[len - 1] == ' ' || buf[len - 1] == '\r')) len--;
  buf[len] = 0;
  int nrows = 1; for (size_t i = 0; i < len; i++) if (buf[i] == '\n') nrows++;
  int h = nrows / 2;
  Grid *grid = grid_new(1 << 10);
  int x = 0, y = 0;
  for (size_t i = 0; i <= len; i++) {
    if (i == len || buf[i] == '\n') { y++; x = 0; continue; }
    if (buf[i] == '#') put(&grid, pack(x - h, y - h), INFECTED);
    x++;
  }
  static const int next1[4] = {INFECTED, 0, CLEAN, 0};
  static const int next2[4] = {WEAKENED, INFECTED, FLAGGED, CLEAN};
  printf("part1 %ld\n", bursts(grid, 10000, next1));
  printf("part2 %ld\n", bursts(grid, 10000000, next2));
}
