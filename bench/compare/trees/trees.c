#include <stdio.h>
#include <stdlib.h>
typedef struct T { struct T *l, *r; } T;
static T *mk(int d) { T *t = malloc(sizeof *t); if (d == 0) t->l = t->r = NULL; else { t->l = mk(d - 1); t->r = mk(d - 1); } return t; }
static long chk(T *t) { return t->l ? 1 + chk(t->l) + chk(t->r) : 1; }
static void rel(T *t) { if (t->l) { rel(t->l); rel(t->r); } free(t); }
int main(void) {
    long s = 0;
    for (int i = 0; i < 40; i++) { T *t = mk(16); s += chk(t); rel(t); }
    printf("%ld\n", s); return 0;
}
