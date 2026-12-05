// AoC 2017 day 22: a virus walking an infinite grid. The grid is a Map of (x, y) to state.
const fs = require("fs");
const CLEAN = 0, WEAKENED = 1, INFECTED = 2, FLAGGED = 3;
const TURNS = [3, 0, 1, 2];                       // how many right turns
const DX = [0, 1, 0, -1], DY = [-1, 0, 1, 0];     // up right down left
const key = (x, y) => (x + 1048576) * 2097152 + (y + 1048576);

function bursts(grid, n, next) {
  grid = new Map(grid);
  let x = 0, y = 0, d = 0, infections = 0;
  for (let i = 0; i < n; i++) {
    const k = key(x, y);
    const s = grid.get(k) ?? CLEAN;
    d = (d + TURNS[s]) % 4;
    const s2 = next[s];
    grid.set(k, s2);
    x += DX[d]; y += DY[d];
    if (s2 === INFECTED) infections++;
  }
  return infections;
}

const rows = fs.readFileSync(process.argv[2], "utf8").trim().split("\n");
const h = Math.floor(rows.length / 2);
const grid = new Map();
rows.forEach((row, y) => { for (let x = 0; x < row.length; x++) if (row[x] === "#") grid.set(key(x - h, y - h), INFECTED); });
console.log("part1", bursts(grid, 10000, [INFECTED, -1, CLEAN, -1]));
console.log("part2", bursts(grid, 10000000, [WEAKENED, INFECTED, FLAGGED, CLEAN]));
