// AoC 2015 day 18: Game of Life on a 100x100 grid, a flat array of 0/1
const fs = require('fs');
const N = 100;
const deltas = [];
for (let dr = -1; dr <= 1; dr++) for (let dc = -1; dc <= 1; dc++) if (dr !== 0 || dc !== 0) deltas.push([dr, dc]);
function step(g) {
  const o = new Int32Array(N * N);
  for (let i = 0; i < N * N; i++) {
    const r = Math.floor(i / N), c = i % N;
    let n = 0;
    for (const [dr, dc] of deltas) {
      const rr = r + dr, cc = c + dc;
      if (rr >= 0 && rr < N && cc >= 0 && cc < N) n += g[rr * N + cc];
    }
    o[i] = (n === 3 || (n === 2 && g[i] === 1)) ? 1 : 0;
  }
  return o;
}
const corners = [0, N - 1, N * (N - 1), N * N - 1];
function stuck(g) { g = Int32Array.from(g); for (const c of corners) g[c] = 1; return g; }
const run = (g, f) => { for (let k = 0; k < 100; k++) g = f(g); return g; };
const sum = g => g.reduce((a, b) => a + b, 0);
const text = fs.readFileSync(process.argv[2], 'utf8').trim().split(/\r?\n/).join('');
const g = Int32Array.from(text, ch => ch === '#' ? 1 : 0);
console.log("part1", sum(run(g, step)));
console.log("part2", sum(run(stuck(g), x => stuck(step(x)))));
