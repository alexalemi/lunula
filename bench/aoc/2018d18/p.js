// AoC 2018 day 18: lumber collection automaton. Part 2 finds the cycle in the sequence of grids.
const fs = require('fs');

function step(w, h, g) {
  const out = new Array(w * h);
  for (let i = 0; i < w * h; i++) {
    const x = i % w, y = Math.floor(i / w);
    let tree = 0, yard = 0;
    for (let dy = -1; dy <= 1; dy++)
      for (let dx = -1; dx <= 1; dx++) {
        const a = x + dx, b = y + dy;
        if ((dx !== 0 || dy !== 0) && a >= 0 && a < w && b >= 0 && b < h) {
          const c = g[b * w + a];
          if (c === '|') tree++; else if (c === '#') yard++;
        }
      }
    const c = g[i];
    out[i] = c === '.' ? (tree >= 3 ? '|' : '.')
           : c === '|' ? (yard >= 3 ? '#' : '|')
           : (yard >= 1 && tree >= 1 ? '#' : '.');
  }
  return out.join('');
}

function value(g) {
  let t = 0, y = 0;
  for (const c of g) { if (c === '|') t++; else if (c === '#') y++; }
  return t * y;
}

const rows = fs.readFileSync(process.argv[2], 'utf8').trim().split('\n');
const w = rows[0].length, h = rows.length;
let g = rows.join('');
const target = 1000000000;
// seen: grid -> minute; stops at the first repeat
const gs = [], seen = new Map();
while (!seen.has(g)) {
  seen.set(g, gs.length);
  gs.push(g);
  g = step(w, h, g);
}
const start = seen.get(g);
const period = gs.length - start;
console.log('part1', value(gs[10]));
console.log('part2', value(gs[start + (target - start) % period]));
