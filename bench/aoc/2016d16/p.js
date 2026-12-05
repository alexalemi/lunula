// AoC 2016 day 16: dragon curve data and its checksum, as a byte array grown by doubling.
const fs = require("fs");
function dragon(a, n) { // a, 0, then a reversed and flipped
  const b = new Uint8Array(2 * n + 1);
  b.set(a.subarray(0, n));
  for (let i = n - 1, j = n + 1; i >= 0; i--, j++) b[j] = 1 - a[i];
  return b;
}
function fill(a, len) { let n = a.length; while (n < len) { a = dragon(a, n); n = a.length; } return a.subarray(0, len); }
function checksum(v) {
  const n = v.length;
  let chunk = 1;
  while (Math.floor(n / chunk) % 2 === 0) chunk *= 2;
  let out = "";
  for (let k = 0; k < n / chunk; k++) {
    let s = 0;
    for (let i = k * chunk; i < (k + 1) * chunk; i++) s += v[i];
    out += s % 2 === 0 ? "1" : "0";
  }
  return out;
}
const a = Uint8Array.from(fs.readFileSync(process.argv[2], "utf8").trim(), c => +c);
console.log("part1", checksum(fill(a, 272)));
console.log("part2", checksum(fill(a, 35651584)));
