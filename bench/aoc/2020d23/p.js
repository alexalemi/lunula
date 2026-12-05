// AoC 2020 day 23: crab cups. Successor array (next[c] = cup after c); 10M moves over 1M cups.
const fs = require('fs');

function play(cups, total, moves) {
  const n = cups.length;
  const all = (i) => (i < n ? cups[i] : i + 1);
  const succ = new Int32Array(total + 1);
  for (let i = 0; i < total; i++) succ[all(i)] = all((i + 1) % total);
  let cur = cups[0];
  for (let k = 0; k < moves; k++) {
    const a = succ[cur], b = succ[a], c = succ[b];
    let d = cur - 1;
    for (;;) {
      if (d === 0) d = total;
      if (d === a || d === b || d === c) d--; else break;
    }
    const afterC = succ[c], afterDest = succ[d];
    succ[cur] = afterC; succ[c] = afterDest; succ[d] = a;
    cur = afterC;
  }
  return succ;
}

const cups = Array.from(fs.readFileSync(process.argv[2], 'utf8').trim(), (ch) => Number(ch));
const s1 = play(cups, 9, 100);
const s2 = play(cups, 1000000, 10000000);
let out = '';
for (let c = s1[1]; c !== 1; c = s1[c]) out += c;
console.log('part1', out);
console.log('part2', String(s2[1] * s2[s2[1]]));
