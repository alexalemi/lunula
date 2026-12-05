// AoC 2015 day 20: first house with at least N presents, by a sieve over the elves
const fs = require('fs');
function sieve(limit, per, maxVisits) {
  const houses = new Float64Array(limit + 1);
  for (let e = 1; e <= limit; e++) {
    const last = Math.min(limit, e * maxVisits), add = per * e;
    for (let h = e; h <= last; h += e) houses[h] += add;
  }
  return houses;
}
function firstHouse(houses, target) {
  let h = 1;
  while (houses[h] < target) h++;
  return h;
}
const target = parseInt(fs.readFileSync(process.argv[2], 'utf8').trim(), 10);
const limit = Math.floor(target / 10);
console.log("part1", firstHouse(sieve(limit, 10, limit), target));
console.log("part2", firstHouse(sieve(limit, 11, 50), target));
