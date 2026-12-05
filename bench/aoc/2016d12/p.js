// AoC 2016 day 12: assembunny. Registers a b c d; an operand is a register index or a number.
const fs = require('fs');
const REGS = { a: 0, b: 1, c: 2, d: 3 };
const operand = s => s in REGS ? { reg: true, v: REGS[s] } : { reg: false, v: parseInt(s, 10) };
const parse = l => { const [op, ...args] = l.split(' '); return { op, args: args.map(operand) }; };
function run(prog, init) {
  const r = init.slice(), n = prog.length;
  let pc = 0;
  while (pc < n) {
    const { op, args } = prog[pc];
    const x = args[0], val = o => o.reg ? r[o.v] : o.v;
    if (op === 'cpy') { r[args[1].v] = val(x); pc++; }
    else if (op === 'inc') { r[x.v]++; pc++; }
    else if (op === 'dec') { r[x.v]--; pc++; }
    else pc += val(x) === 0 ? 1 : val(args[1]);
  }
  return r;
}
const prog = fs.readFileSync(process.argv[2], 'utf8').trim().split(/\r?\n/).map(parse);
console.log("part1", run(prog, [0, 0, 0, 0])[0]);
console.log("part2", run(prog, [0, 0, 1, 0])[0]);
