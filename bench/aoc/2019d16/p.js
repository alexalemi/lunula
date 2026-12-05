// AoC 2019 day 16: Flawed Frequency Transmission; part 1 by prefix sums per phase, part 2 by in-place suffix sums on the tail.
const fs = require('fs');

function phase(v) {
  const n = v.length;
  const pre = new Int32Array(n + 1);
  for (let j = 0; j < n; j++) pre[j + 1] = pre[j] + v[j];   // pre[j] = sum of v[0..j)
  const out = new Int32Array(n);
  for (let i = 0; i < n; i++) {
    const m = i + 1;
    // + on [m-1, 2m-1), - on [3m-1, 4m-1), period 4m
    let acc = 0;
    for (let s = m - 1; s < n; s += 4 * m)
      acc += (pre[Math.min(s + m, n)] - pre[s]) - (pre[Math.min(s + 3 * m, n)] - pre[Math.min(s + 2 * m, n)]);
    out[i] = Math.abs(acc) % 10;
  }
  return out;
}

function suffixPhase(v) {
  let s = 0;
  for (let i = v.length - 1; i >= 0; i--) {
    s = (s + v[i]) % 10;
    v[i] = s;
  }
}

const text = fs.readFileSync(process.argv[2], 'utf8').trim();
const digits = Int32Array.from(text, c => c.charCodeAt(0) - 48);
const cnt = digits.length;
const offset = parseInt(text.slice(0, 7), 10);
const n = 10000 * cnt;
const tail = new Int32Array(n - offset);
for (let k = 0; k < tail.length; k++) tail[k] = digits[(offset + k) % cnt];
let d = digits;
for (let r = 0; r < 100; r++) d = phase(d);
console.log('part1', Array.from(d.subarray(0, 8)).join(''));
for (let r = 0; r < 100; r++) suffixPhase(tail);
console.log('part2', Array.from(tail.subarray(0, 8)).join(''));
