// AoC 2018 day 14: the recipe scoreboard, a byte array of digits grown until the answer appears (tens of millions for part 2).
const fs = require('fs');

let board, cnt;

function endsWith(pat, at) {          // does pat occur in board ending just before index at?
  const n = pat.length, s = at - n;
  if (s < 0) return false;
  for (let i = 0; i < n; i++) if (board[s + i] !== pat[i]) return false;
  return true;
}

function push(d) {
  if (cnt === board.length) {
    const nb = new Uint8Array(cnt * 2);
    nb.set(board);
    board = nb;
  }
  board[cnt++] = d;
}

function runUntil(done) {             // grows the board until done(n) gives a value
  board = new Uint8Array(65536);
  cnt = 0;
  push(3); push(7);
  let a = 0, b = 1;
  for (;;) {
    const ra = board[a], rb = board[b], t = ra + rb;
    if (t >= 10) { push(1); push(t - 10); } else push(t);
    const n = cnt;
    const r = done(n);
    if (r !== null) return r;
    a = (a + ra + 1) % n;
    b = (b + rb + 1) % n;
  }
}

const s = fs.readFileSync(process.argv[2], 'utf8').trim();
const n = parseInt(s, 10);
const pat = Array.from(s, c => c.charCodeAt(0) - 48);
const plen = pat.length;
console.log('part1', runUntil(c => c >= n + 10 ? Array.from(board.subarray(n, n + 10)).join('') : null));
console.log('part2', runUntil(c => endsWith(pat, c) ? c - plen : endsWith(pat, c - 1) ? c - 1 - plen : null));
