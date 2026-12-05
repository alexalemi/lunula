// AoC 2024 day 6: the guard's walk; part 2 puts an obstacle on each visited cell and looks for a loop. Positions are ints into the text (row stride w+1); loop detection remembers states only at turns.
const fs = require('fs');

function walk(text, n, start, steps, extra) {
  let p = start, d = 0;
  const turns = new Set();
  const visited = extra === null ? new Set([start]) : null;
  for (;;) {
    const nxt = p + steps[d];
    const ch = nxt < 0 || nxt >= n ? '\n' : text[nxt];
    if (ch === '\n') return [false, visited];
    if (ch === '#' || nxt === extra) {
      const key = p * 4 + d;
      if (turns.has(key)) return [true, null];
      turns.add(key);
      d = (d + 1) % 4;
    } else {
      p = nxt;
      if (visited !== null) visited.add(nxt);
    }
  }
}

const text = fs.readFileSync(process.argv[2], 'utf8');
const n = text.length;
const w = text.indexOf('\n');
const start = text.indexOf('^');
const steps = [-(w + 1), 1, w + 1, -1];
const visited = walk(text, n, start, steps, null)[1];
console.log('part1', visited.size);
visited.delete(start);
let loops = 0;
for (const p of visited) if (walk(text, n, start, steps, p)[0]) loops++;
console.log('part2', loops);
