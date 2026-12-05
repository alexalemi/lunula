// AoC 2024 day 6: the guard's walk; part 2 puts an obstacle on each visited cell and looks for a loop. Positions are ints into the text (row stride w+1); loop detection remembers states only at turns.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *text; static long n; static int steps[4];
static int start;
static int *turns; static int stamp;
static char *visited;

// returns 1 if the walk loops; if rec, marks visited cells
static int walk(long extra, int rec) {
    stamp++;
    long p = start; int d = 0;
    if (rec) visited[start] = 1;
    for (;;) {
        long nxt = p + steps[d];
        char ch = (nxt < 0 || nxt >= n) ? '\n' : text[nxt];
        if (ch == '\n') return 0;
        if (ch == '#' || nxt == extra) {
            long key = p * 4 + d;
            if (turns[key] == stamp) return 1;
            turns[key] = stamp;
            d = (d + 1) & 3;
        } else {
            p = nxt;
            if (rec) visited[p] = 1;
        }
    }
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    text = malloc(n + 1); n = fread(text, 1, n, f); text[n] = 0; fclose(f);
    int w = strchr(text, '\n') - text;
    start = strchr(text, '^') - text;
    steps[0] = -(w + 1); steps[1] = 1; steps[2] = w + 1; steps[3] = -1;
    turns = calloc(n * 4, sizeof(int)); visited = calloc(n, 1);
    walk(-1, 1);
    long count = 0, loops = 0;
    for (long p = 0; p < n; p++) if (visited[p]) count++;
    printf("part1 %ld\n", count);
    for (long p = 0; p < n; p++)
        if (visited[p] && p != start && walk(p, 0)) loops++;
    printf("part2 %ld\n", loops);
    return 0;
}
