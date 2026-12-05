// AoC 2023 day 17: Clumsy Crucible. Dijkstra with a bucket queue (a Map from distance to an array of states); a state is a cell and the axis it was entered along; each move turns and goes lo..hi steps.
const fs = require('fs');

function leastHeat(grid, lo, hi) {
  const h = grid.length, w = grid[0].length;
  const done = new Uint8Array(h * w * 2);
  const buckets = new Map([[0, [0, 1]]]);
  let d = 0;
  for (;;) {
    const bucket = buckets.get(d);
    if (bucket === undefined || bucket.length === 0) { buckets.delete(d); d++; continue; }
    const s = bucket.pop();
    const axis = s & 1, cell = s >> 1;
    const r = Math.floor(cell / w), c = cell % w;
    if (r === h - 1 && c === w - 1) return d;
    if (done[s]) continue;
    done[s] = 1;
    for (const sign of [1, -1]) {
      const dr = axis === 0 ? 0 : sign, dc = axis === 0 ? sign : 0;
      let cost = 0;
      for (let k = 1; k <= hi; k++) {
        const r2 = r + k * dr, c2 = c + k * dc;
        if (r2 < 0 || r2 >= h || c2 < 0 || c2 >= w) break;
        cost += grid[r2][c2];
        if (k >= lo) {
          const nd = d + cost, t = (r2 * w + c2) * 2 + (1 - axis);
          const b = buckets.get(nd);
          if (b === undefined) buckets.set(nd, [t]); else b.push(t);
        }
      }
    }
  }
}

const grid = fs.readFileSync(process.argv[2], 'utf8').split('\n').filter((l) => l.trim() !== '')
  .map((l) => Array.from(l, Number));
console.log('part1', leastHeat(grid, 1, 3));
console.log('part2', leastHeat(grid, 4, 10));
