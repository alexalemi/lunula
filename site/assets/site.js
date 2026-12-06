// The Lunula site: examples that run, the REPL, the playground, the reference's filter, the theme switch.
// Pages read without this file; it adds the controls. The interpreter (lunula-worker.js, about 1 MB) is fetched
// the first time something runs, and runs in a worker, so Stop can end a program that would never finish.
(() => {
  'use strict';
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };

  // ── the interpreter ──
  // run(mode, src) resolves to what session.js gives, or to {stopped: true} when stop() ended it.
  const engine = {
    worker: null, used: false, seq: 0, waiting: new Map(), listeners: [],
    start() {
      if (this.worker) return;
      this.worker = new Worker('lunula-worker.js');
      this.used = false;
      this.worker.onmessage = e => {
        const w = this.waiting.get(e.data.id);
        if (!w) return;
        this.waiting.delete(e.data.id);
        if (e.data.res.trap) this.end();     // the interpreter itself failed: the next run starts a new one
        w(e.data.res);
      };
      this.worker.onerror = () => this.end('!The interpreter could not start in this browser.');
    },
    end(error) {
      if (this.worker) this.worker.terminate();
      this.worker = null;
      for (const w of this.waiting.values()) w(error ? { out: [], r: error, notes: [] } : { stopped: true });
      this.waiting.clear();
      for (const f of this.listeners) f();
    },
    stop() { this.end(); },
    fresh() { if (this.used) this.end(); },
    run(mode, src) {
      this.start();
      this.used = true;
      return new Promise(done => { const id = ++this.seq; this.waiting.set(id, done); this.worker.postMessage({ id, mode, src }); });
    },
    get busy() { return this.waiting.size > 0; },
  };

  // ── colouring, as site/hl.lun does it when the site is built ──
  const FORMS = new Set('def defn defmacro defmethod defpromote defc fn let if loop recur quote do cond case when when-not when-let if-let if-not match try catch raise import for doseq dotimes and or'.split(' '));
  const DEFINERS = new Set(['def', 'defn', 'defmacro', 'defmethod']);
  const TOKEN = /([ \n\t\r,]+)|(;[^\n]*)|(#"[^"]*"?|"(?:\\[\s\S]|[^"\\])*"?)|([()[\]{}])|(['`~@^])|([^ \n\t\r,()[\]{}";'`~@^]+)|([\s\S])/g;
  function tokens(src) {
    const out = []; let afterDef = false;
    for (const m of src.matchAll(TOKEN)) {
      let c = null; const t = m[0];
      if (m[2]) c = /^;;\s*=>/.test(t) ? 'r' : /^;;\s*raises/.test(t) ? 'x' : 'c';
      else if (m[3]) c = 's';
      else if (m[4]) c = 'p';
      else if (m[6]) {
        c = t[0] === ':' ? 'k' : /^[+-]?\d/.test(t) || t === 'true' || t === 'false' || t === 'nil' ? 'n'
          : t[0] === '#' && t.length > 1 ? 't' : afterDef ? 'd' : /^\*[^*]+\*$/.test(t) ? 'e' : FORMS.has(t) ? 'f' : null;
        afterDef = DEFINERS.has(t);
      }
      if (c) out.push([m.index, m.index + t.length, c]);
    }
    return out;
  }
  const esc = s => s.replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
  function markup(src) {
    let at = 0, html = '';
    for (const [a, b, c] of tokens(src)) { html += esc(src.slice(at, a)) + `<span class="${c}">${esc(src.slice(a, b))}</span>`; at = b; }
    return html + esc(src.slice(at));
  }
  // Code being edited is plain text, coloured by ranges (the CSS Custom Highlight API), so the caret is never
  // disturbed. A browser without it shows edited code in one colour.
  const edited = new Map();   // code element -> its ranges, by class
  function paint() {
    if (!CSS.highlights) return;
    const by = {};
    for (const ranges of edited.values()) for (const [c, r] of ranges) (by[c] ||= []).push(r);
    for (const c of 'c r x s k n f d e t p') { if (by[c]) CSS.highlights.set('lun-' + c, new Highlight(...by[c])); else CSS.highlights.delete('lun-' + c); }
  }
  function recolour(code) {
    if (!CSS.highlights) return;
    const nodes = [], walker = document.createTreeWalker(code, NodeFilter.SHOW_TEXT);
    let text = '';
    for (let n = walker.nextNode(); n; n = walker.nextNode()) { nodes.push([n, text.length]); text += n.data; }
    const place = (i, end) => {    // offset i in the text -> a text node and an offset in it
      for (let k = nodes.length - 1; k >= 0; k--) if (nodes[k][1] < i || (!end && nodes[k][1] === i) || k === 0) return [nodes[k][0], i - nodes[k][1]];
    };
    const ranges = [];
    if (nodes.length) for (const [a, b, c] of tokens(text)) { const r = new Range(); r.setStart(...place(a)); r.setEnd(...place(b, true)); ranges.push([c, r]); }
    edited.set(code, ranges);
    paint();
  }
  const canEdit = (() => { const d = document.createElement('div'); try { d.contentEditable = 'plaintext-only'; } catch (e) { return false; } return d.contentEditable === 'plaintext-only'; })();
  function editable(code, label) {
    if (!canEdit) return;
    code.contentEditable = 'plaintext-only';
    code.spellcheck = false;
    code.setAttribute('role', 'textbox');
    code.setAttribute('aria-multiline', 'true');
    code.setAttribute('aria-label', label);
    code.setAttribute('autocapitalize', 'off');
    const flatten = () => { if (!edited.has(code)) { code.textContent = code.textContent; recolour(code); } };
    code.addEventListener('focus', flatten);
    code.addEventListener('input', () => recolour(code));
  }
  const source = code => code.textContent.replace(/\u00a0/g, ' ');

  // ── showing what ran ──
  const span = (c, t) => `<span class="${c}">${esc(t)}</span>`;
  function shown(res) {
    if (res.stopped) return span('note', 'Stopped.');
    const lines = res.out.map(l => span('p', l));
    for (const n of res.notes || []) lines.push(n.text[0] === '!' ? span('e', 'raised: ' + n.text.slice(1)) : span('v', n.text));
    if (res.r[0] === '!') lines.push(span('e', res.r.slice(1)));
    else if (!(res.notes && res.notes.length) || res.r !== 'nil') lines.push(span('v', res.r));
    return lines.join('\n');
  }

  // ── examples ──
  // On a page whose cells share a session (data-run="session"), running one first runs those above it that have
  // not run yet in this interpreter. A guide's block (data-run="fresh") is a program of its own: a new interpreter.
  const cells = $$('figure.cell[data-run="session"], figure.cell[data-run="fresh"]');
  const sessionCells = cells.filter(c => c.dataset.run === 'session');
  let ranTo = 0;                      // how many of the session's cells this interpreter has run, from the top
  engine.listeners.push(() => { ranTo = 0; });
  async function runCell(cell) {
    if (engine.busy) return;
    const code = $('pre.src code', cell), bar = $('.bar', cell);
    let out = $('pre.out code', cell);
    if (!out) { const pre = el('pre', { className: 'out' }, out = el('code')); pre.setAttribute('aria-live', 'polite'); cell.append(pre); }
    cell.classList.add('busy');
    $('.run', bar).hidden = true; $('.stop', bar).hidden = false;
    const slow = setTimeout(() => { $('.hint', bar).textContent = 'Starting the interpreter…'; }, 400);
    let res;
    if (cell.dataset.run === 'fresh') { engine.fresh(); res = await engine.run('forms', source(code)); }
    else {
      const i = sessionCells.indexOf(cell);
      for (; ranTo < i; ranTo++) { res = await engine.run('cell', source($('pre.src code', sessionCells[ranTo]))); if (res.stopped) break; }
      if (!res || !res.stopped) { res = await engine.run('cell', source(code)); if (!res.stopped && ranTo === i) ranTo = i + 1; }
    }
    clearTimeout(slow);
    $('.hint', bar).textContent = hint;
    out.innerHTML = shown(res);
    cell.classList.remove('busy');
    $('.run', bar).hidden = false; $('.stop', bar).hidden = true;
  }
  const mac = /Mac|iPhone|iPad/.test(navigator.platform);
  const hint = canEdit ? `Edit it, then ${mac ? '⌘' : 'Ctrl'}+Enter` : '';
  for (const cell of cells) {
    const code = $('pre.src code', cell);
    const run = el('button', { className: 'run', type: 'button', textContent: 'Run' });
    const stop = el('button', { className: 'stop', type: 'button', textContent: 'Stop', hidden: true });
    run.onclick = () => runCell(cell);
    stop.onclick = () => engine.stop();
    $('pre.src', cell).after(el('div', { className: 'bar' }, el('span', { className: 'hint', textContent: hint }), stop, run));
    editable(code, 'Lunula code. Control+Enter runs it.');
    code.addEventListener('keydown', e => {
      if (e.key === 'Enter' && (e.ctrlKey || e.metaKey || e.shiftKey) && !e.isComposing) { e.preventDefault(); runCell(cell); }
    });
  }

  // ── a REPL: the home page's, and the playground's ──
  function repl(box, before) {
    const log = $('.log code', box) || box.appendChild(el('pre', { className: 'log' }, el('code'))).firstChild;
    const input = el('textarea', { rows: 1, spellcheck: false, value: box.dataset.try || '' });
    input.setAttribute('aria-label', 'Lunula code. Enter runs it, Shift+Enter adds a line.');
    input.setAttribute('autocapitalize', 'off');
    const run = el('button', { className: 'run', type: 'submit', textContent: 'Run' });
    const stop = el('button', { className: 'stop', type: 'button', textContent: 'Stop', hidden: true });
    const form = el('form', {}, el('span', { className: 'prompt', textContent: '>' }), input, stop, run);
    box.append(form);
    $('.log', box).setAttribute('aria-live', 'polite');
    const history = []; let at = 0;
    const put = html => { log.insertAdjacentHTML('beforeend', (log.textContent ? '\n' : '') + html); $('.log', box).scrollTop = 1e9; };
    stop.onclick = () => engine.stop();
    form.onsubmit = async e => {
      e.preventDefault();
      const src = input.value.trim();
      if (!src || engine.busy) return;
      history.push(src); at = history.length; input.value = '';
      put(`<span class="i">&gt; ${markup(src)}</span>`);
      run.hidden = true; stop.hidden = false;
      const slow = setTimeout(() => put(span('note', 'Starting the interpreter…')), 400);
      if (before) await before();
      const res = await engine.run('cell', src);
      clearTimeout(slow);
      put(shown(res));
      run.hidden = false; stop.hidden = true;
      input.focus();
    };
    input.addEventListener('keydown', e => {
      if (e.isComposing) return;
      if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); form.requestSubmit(); }
      else if (e.key === 'ArrowUp' && !input.value.slice(0, input.selectionStart).includes('\n') && at > 0) { e.preventDefault(); input.value = history[--at]; }
      else if (e.key === 'ArrowDown' && !input.value.slice(input.selectionEnd).includes('\n') && at < history.length) { e.preventDefault(); input.value = history[++at] || ''; }
    });
    return { put, clear() { log.textContent = ''; } };
  }
  const home = $('#repl');
  if (home && !$('#pg')) repl(home);

  // ── the playground ──
  const pg = $('#pg');
  if (pg) {
    const code = $('pre.src code', pg), out = $('pre.out code', pg), msg = $('.msg', pg), pick = $('select', pg);
    const examples = JSON.parse($('#pg-examples').textContent);
    const enc = s => btoa(String.fromCharCode(...new TextEncoder().encode(s))).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
    const dec = s => new TextDecoder().decode(Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0)));
    const keep = () => { try { localStorage.setItem('lunula-playground', source(code)); } catch (e) {} };
    const set = src => { code.textContent = src; recolour(code); };
    const bar = $('.pg-bar', pg);
    const run = el('button', { className: 'run', type: 'button', textContent: 'Run' });
    const stop = el('button', { className: 'stop', type: 'button', textContent: 'Stop', hidden: true });
    const share = el('button', { className: 'btn', type: 'button', textContent: 'Copy link' });
    bar.prepend(run, stop); pick.after(share);
    pick.hidden = false;
    editable(code, 'Lunula code. Control+Enter runs it.');
    let ran = false;                 // whether this interpreter has run the program in the editor
    engine.listeners.push(() => { ran = false; });
    const go = async () => {
      if (engine.busy) return;
      keep(); engine.fresh();
      run.hidden = true; stop.hidden = false; msg.textContent = 'Running…';
      const res = await engine.run('cell', source(code));
      ran = !res.stopped;
      out.innerHTML = shown(res);
      run.hidden = false; stop.hidden = true; msg.textContent = '';
    };
    const line = repl($('#repl'), async () => { if (!ran) { ran = true; await engine.run('cell', source(code)); } });
    run.onclick = () => { line.clear(); go(); };
    stop.onclick = () => engine.stop();
    code.addEventListener('keydown', e => {
      if (e.key === 'Enter' && (e.ctrlKey || e.metaKey || e.shiftKey) && !e.isComposing) { e.preventDefault(); line.clear(); go(); }
    });
    code.addEventListener('input', () => { ran = false; });
    pick.onchange = () => { if (pick.value !== '') { set(examples[+pick.value][1]); pick.value = ''; line.clear(); go(); } };
    share.onclick = () => {
      history.replaceState(null, '', '#code=' + enc(source(code)));
      (navigator.clipboard ? navigator.clipboard.writeText(location.href) : Promise.reject())
        .then(() => { msg.textContent = 'Link copied. The code is in the link itself.'; }, () => { msg.textContent = 'The link is in the address bar.'; });
    };
    const linked = /^#code=(.+)$/.exec(location.hash);
    let first = null;
    try { first = linked ? dec(linked[1]) : localStorage.getItem('lunula-playground'); } catch (e) {}
    if (first != null && first !== source(code)) { set(first); out.textContent = ''; }
  }

  // ── the reference's filter ──
  const filter = $('#ref-filter');
  if (filter) {
    const items = $$('.ref'), cats = $$('.ref-cat'), count = $('.ref-count');
    const apply = () => {
      const q = filter.value.trim().toLowerCase();
      let n = 0;
      for (const e of items) { e.hidden = q !== '' && !e.dataset.k.includes(q); if (!e.hidden) n++; }
      for (const c of cats) c.hidden = !$('.ref:not([hidden])', c);
      count.textContent = q ? `${n} of ${items.length} names` : `${items.length} names`;
    };
    filter.hidden = false;
    filter.addEventListener('input', apply);
    apply();
  }

  // ── light and dark: the system's choice, or the other one if asked (kept in localStorage) ──
  const meta = $('meta[name="color-scheme"]');
  const system = matchMedia('(prefers-color-scheme: dark)');
  const shownScheme = () => meta.content === 'light' || meta.content === 'dark' ? meta.content : system.matches ? 'dark' : 'light';
  const theme = el('button', { className: 'theme', type: 'button' });
  const label = () => { theme.textContent = shownScheme() === 'dark' ? 'Light' : 'Dark'; theme.setAttribute('aria-label', `Switch to the ${shownScheme() === 'dark' ? 'light' : 'dark'} theme`); };
  theme.onclick = () => {
    const target = shownScheme() === 'dark' ? 'light' : 'dark';
    const same = target === (system.matches ? 'dark' : 'light');
    try { same ? localStorage.removeItem('color-scheme') : localStorage.setItem('color-scheme', target); } catch (e) {}
    meta.content = same ? 'light dark' : target;
    label();
  };
  system.addEventListener('change', label);
  addEventListener('storage', e => { if (e.key === 'color-scheme') { meta.content = e.newValue || 'light dark'; label(); } });
  label();
  $('.top nav').append(theme);
})();
