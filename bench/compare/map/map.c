/* open addressing, linear probing, growing at 1/2 load; keys are non-negative */
#include <stdio.h>
#include <stdlib.h>
typedef struct { long *k, *v; size_t cap, n; } Map;
static size_t h(long k) { return (size_t)k * 0x9E3779B97F4A7C15ull; }
static void put_raw(Map *m, long k, long v) {
    size_t i = h(k) & (m->cap - 1);
    while (m->k[i] != -1 && m->k[i] != k) i = (i + 1) & (m->cap - 1);
    if (m->k[i] == -1) { m->k[i] = k; m->n++; }
    m->v[i] = v;
}
static void grow(Map *m) {
    long *ok = m->k, *ov = m->v; size_t oc = m->cap;
    m->cap = oc ? oc * 2 : 16; m->n = 0;
    m->k = malloc(m->cap * sizeof(long)); m->v = malloc(m->cap * sizeof(long));
    for (size_t i = 0; i < m->cap; i++) m->k[i] = -1;
    for (size_t i = 0; i < oc; i++) if (ok[i] != -1) put_raw(m, ok[i], ov[i]);
    free(ok); free(ov);
}
static long *slot(Map *m, long k) {           /* the value cell for k, created as 0 */
    if (2 * (m->n + 1) > m->cap) grow(m);
    size_t i = h(k) & (m->cap - 1);
    while (m->k[i] != -1 && m->k[i] != k) i = (i + 1) & (m->cap - 1);
    if (m->k[i] == -1) { m->k[i] = k; m->v[i] = 0; m->n++; }
    return &m->v[i];
}
static long get(Map *m, long k) {
    size_t i = h(k) & (m->cap - 1);
    while (m->k[i] != -1) { if (m->k[i] == k) return m->v[i]; i = (i + 1) & (m->cap - 1); }
    return -1;
}
int main(void) {
    Map m = {0};
    for (long i = 0; i < 5000000; i++) (*slot(&m, (i * 7919) % 100003))++;
    printf("%zu %ld %ld\n", m.n, get(&m, 0), get(&m, 99999)); return 0;
}
