// AoC 2015 day 10: look-and-say, 40 and 50 rounds, on an array of digits
const fs = require('fs');
function say(ds) {
  const n = ds.length, o = new Uint8Array(2 * n + 2);
  let m = 0, i = 0;
  while (i < n) {
    let j = i;
    while (j < n && ds[j] === ds[i]) j++;
    o[m++] = j - i; o[m++] = ds[i]; i = j;
  }
  return o.subarray(0, m);
}
const rounds = (ds, n) => { for (let k = 0; k < n; k++) ds = say(ds); return ds; };
const start = Uint8Array.from(fs.readFileSync(process.argv[2], 'utf8').trim(), c => +c);
const d40 = rounds(start, 40);
console.log("part1", d40.length);
console.log("part2", rounds(d40, 10).length);
