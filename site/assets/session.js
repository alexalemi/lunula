// One Lunula session over the WebAssembly engine. The same code runs in the page's worker (worker.js) and in
// node when the site is built (site/cells.js), so what a page shows baked in is what Run gives.
//   const s = await lunulaSession(Lunula)      Lunula: the factory that lunula.js defines
//   s.cell(src)   -> {out: [printed lines], r: "printed value" | "!error text"}      a whole cell, its last value
//   s.forms(src)  -> {out, r, notes: [{line, text}]}     a guide's block: the value of each form that has a
//                    `;; =>` or `;; raises` comment, by its line (text starts with ! when it raised)
(function (root) {
  async function lunulaSession(Lunula) {
    let out = [];
    const m = await Lunula({ print: s => out.push(s), printErr: s => out.push(s) });
    const ev = m.cwrap('lunula_eval', 'string', ['string']);
    const lit = s => '"' + s.replace(/[\\"]/g, c => '\\' + c) + '"';
    function cell(src) {
      out = [];
      let r;
      try { r = ev(src); } catch (e) { return { out, r: '!' + String(e), trap: true }; }
      return { out, r };
    }
    // A block of a guide is one program, as tests/guides.sh runs it: a form with `;; => value` after it has its
    // value noted, one with `;; raises` is tried and what it raised noted, and the rest run as they are.
    const MARK = '\u0002';
    function forms(src) {
      const at = cell('(map (fn [f] [(f :start) (f :end)]) (read-forms ' + lit(src) + '))');
      if (at.r.startsWith('!')) return { ...cell(src), notes: [] };
      const chars = Array.from(src), spans = JSON.parse(at.r.replace(/ /g, ','));
      let prog = '(defn %note [i x] (*println* (str "' + MARK + '" i " " (pr-str x))) x)\n' +
        '(defn %note-error [i e] (*println* (str "' + MARK + '" i " !" (if (and (map? e) (e :message)) (str (e :message) " [" (pr-str (e :error)) "]") (pr-str e)))) nil)\n';
      let last = 0;
      spans.forEach(([a, b], i) => {
        const form = chars.slice(a, b).join('');
        const after = chars.slice(b, i + 1 < spans.length ? spans[i + 1][0] : chars.length).join('');
        const note = /^\s*;;\s*(=>|raises)/.exec(after);
        prog += chars.slice(last, a).join('');
        prog += !note ? form
          : note[1] === '=>' ? '(%note ' + i + ' ' + form + ')'
          : '(try (%note ' + i + ' (eval (quote ' + form + '))) (catch e (%note-error ' + i + ' e)))';
        last = b;
      });
      const res = cell(prog + chars.slice(last).join('')), notes = [], out = [];
      for (const line of res.out) {
        if (!line.startsWith(MARK)) { out.push(line); continue; }
        const sp = line.indexOf(' '), i = +line.slice(1, sp), text = line.slice(sp + 1);
        notes.push({ line: chars.slice(0, spans[i][0]).filter(c => c === '\n').length + 1, text });
      }
      return { out, r: res.r, trap: res.trap, notes };
    }
    return { cell, forms };
  }
  if (typeof module !== 'undefined' && module.exports) module.exports = lunulaSession;
  else root.lunulaSession = lunulaSession;
})(typeof self !== 'undefined' ? self : this);
