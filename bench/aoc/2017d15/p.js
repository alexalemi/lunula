// AoC 2017 day 15: two generators; count pairs whose low 16 bits agree.
const fs = require("fs");
// x < 2^31 and f < 2^16, so x*f < 2^47 is exact in a double
const gen = (x, f) => (x * f) % 2147483647;
function genMultiple(x, f, m) { let y = gen(x, f); while (y % m !== 0) y = gen(y, f); return y; }
function judge(a, b, n, stepA, stepB) {
  let hits = 0;
  for (let i = 0; i < n; i++) {
    a = stepA(a); b = stepB(b);
    if ((a & 0xffff) === (b & 0xffff)) hits++;
  }
  return hits;
}
const [a, b] = fs.readFileSync(process.argv[2], "utf8").match(/\d+/g).map(Number);
console.log("part1", judge(a, b, 40000000, x => gen(x, 16807), x => gen(x, 48271)));
console.log("part2", judge(a, b, 5000000, x => genMultiple(x, 16807, 4), x => genMultiple(x, 48271, 8)));
