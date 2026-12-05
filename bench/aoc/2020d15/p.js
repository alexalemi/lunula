// AoC 2020 day 15: the memory game; seen[x] is the turn x was last spoken (0 = never), 30M turns.
const fs = require('fs');

function play(start, n) {
  const k = start.length;
  const seen = new Int32Array(n);
  for (let i = 0; i < k - 1; i++) seen[start[i]] = i + 1;
  let x = start[k - 1];
  for (let t = k; t < n; t++) {
    const prev = seen[x];
    seen[x] = t;
    x = prev === 0 ? 0 : t - prev;
  }
  return x;
}

const start = fs.readFileSync(process.argv[2], 'utf8').trim().split(',').map(s => parseInt(s, 10));
console.log('part1', play(start, 2020));
console.log('part2', play(start, 30000000));
