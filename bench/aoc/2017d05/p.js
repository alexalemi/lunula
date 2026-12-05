// AoC 2017 day 5: jumps through an array of offsets, changed in place as it goes.
const fs = require("fs");
function steps(jumps, change) {
  const js = Int32Array.from(jumps);
  const n = js.length;
  let pc = 0, cnt = 0;
  while (pc >= 0 && pc < n) {
    const o = js[pc];
    js[pc] = change(o);
    pc += o; cnt++;
  }
  return cnt;
}
const jumps = fs.readFileSync(process.argv[2], "utf8").trim().split("\n").map(Number);
console.log("part1", steps(jumps, o => o + 1));
console.log("part2", steps(jumps, o => o >= 3 ? o - 1 : o + 1));
