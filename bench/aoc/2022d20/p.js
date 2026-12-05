// AoC 2022 day 20: mixing a circular list. ring holds original indices in current order; each move finds the index, cuts it out and puts it back.
const fs = require('fs');

function mix(nums, ring) {
  const n = nums.length, m = n - 1;
  for (let i = 0; i < n; i++) {
    const p = ring.indexOf(i);
    const q = (((p + nums[i]) % m) + m) % m;
    if (q > p) ring.copyWithin(p, p + 1, q + 1);
    else if (q < p) ring.copyWithin(q + 1, q, p);
    ring[q] = i;
  }
}

function coords(nums, ring) {
  const n = nums.length;
  const vals = Array.from(ring, (i) => nums[i]);
  const z = vals.indexOf(0);
  return [1000, 2000, 3000].reduce((s, k) => s + vals[(z + k) % n], 0);
}

// 811589153 * |x| stays far below 2^53 for puzzle inputs, so plain numbers are exact
const nums = fs.readFileSync(process.argv[2], 'utf8').split('\n').filter((l) => l.trim() !== '').map(Number);
const n = nums.length;
const big = nums.map((x) => x * 811589153);
let ring = Int32Array.from({ length: n }, (_, i) => i);
mix(nums, ring);
console.log('part1', String(coords(nums, ring)));
ring = Int32Array.from({ length: n }, (_, i) => i);
for (let r = 0; r < 10; r++) mix(big, ring);
console.log('part2', String(coords(big, ring)));
