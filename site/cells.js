// Runs the site's examples in the WebAssembly engine when the site is built (site/build.lun calls it).
//   node site/cells.js web/lunula.js < jobs.json > results.json
// jobs: [{mode: "session", cells: [src...]} | {mode: "fresh", cells: [src...]}]
// A session job runs its cells in order in one interpreter, as a page does. A fresh job gives each cell an
// interpreter of its own and runs it form by form: the guides' blocks are separate programs.
const path = require('path');
const Lunula = require(path.resolve(process.argv[2]));
const lunulaSession = require('./assets/session.js');
(async () => {
  const jobs = JSON.parse(require('fs').readFileSync(0, 'utf8')), results = [];
  for (const job of jobs) {
    if (job.mode === 'session') {
      const s = await lunulaSession(Lunula);
      results.push(job.cells.map(src => s.cell(src)));
    } else {
      const rs = [];
      for (const src of job.cells) { const s = await lunulaSession(Lunula); rs.push(s.forms(src)); }
      results.push(rs);
    }
  }
  process.stdout.write(JSON.stringify(results));
})().catch(e => { console.error(e); process.exit(1); });
