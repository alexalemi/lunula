#!/usr/bin/env python3
"""Lunula notebooks: an ordinary .lun file, shown as a page of prose and live cells.

  python3 tools/notebook.py file.lun -o out.html     one self-contained page
  python3 tools/notebook.py file.lun --serve [port]  live: rebuilds when the file is saved, the page reloads
  python3 tools/notebook.py dir/ --serve [port]      watch every .lun under dir/, show the one saved last

Top-level `;;` comment lines are markdown prose. Every top-level form is a cell, run in order in one session.
`;; @hide-code` or `;; @hide-result` above a form hides that part of its cell. Single-`;` comments are not shown.
If any top-level line is `;; %%`, a cell is instead the whole run of code between `;; %%` lines, prose and
directives: every form in it runs, and the cell shows the last value.

A result that is a vector of maps with the same keys shows as a table. A value tagged #html shows as HTML:
the notebook trusts its own code, so only open notebooks you trust. See docs/notebook.md.
"""
import html, json, os, re, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
sys.path.insert(0, f'{R}/docs')
from cells import run_wasm, engine, tour_style

# ───── Cells: scan lines, tracking depth and strings, so prose and directives are seen only between forms

def scan(line, depth, instr):
    """[depth, in-string] after one line of code; instr is None, '"' (escapes) or 'raw' (#"...", no escapes)."""
    i, n = 0, len(line)
    while i < n:
        c = line[i]
        if instr == '"':
            if c == '\\': i += 2; continue
            if c == '"': instr = None
        elif instr == 'raw':
            if c == '"': instr = None
        elif c == ';': break
        elif c == '#' and line[i + 1:i + 2] == '"': instr = 'raw'; i += 1
        elif c == '"': instr = '"'
        elif c in '([{': depth += 1
        elif c in ')]}': depth -= 1
        i += 1
    return depth, instr

def parse(text):
    """Blocks in order: ('prose', markdown) or ('code', source, {'hide-code', 'hide-result'})."""
    lines = text.split('\n')
    percent = False; d, s = 0, None
    for ln in lines:                              # percent mode: a `;; %%` line between forms
        if d == 0 and not s and re.match(r'\s*;;\s*%%', ln): percent = True; break
        d, s = scan(ln, d, s)
    blocks, prose, code, flags = [], [], [], set()
    def flush_prose():
        if prose: blocks.append(('prose', '\n'.join(prose))); prose.clear()
    def flush_code():
        src = '\n'.join(code).strip('\n')
        if src.strip() and not all(l.strip().startswith(';') or not l.strip() for l in src.split('\n')):
            blocks.append(('code', src, set(flags))); flags.clear()
        code.clear()
    d, s = 0, None
    for ln in lines:
        st = ln.strip()
        if d == 0 and not s:
            m = re.match(r';;\s*@(hide-code|hide-result)\s*$', st)
            if m:
                if percent: flush_code()
                flush_prose(); flags.add(m.group(1)); continue
            if percent and re.match(r';;\s*%%', st): flush_prose(); flush_code(); continue
            if st.startswith(';;'):
                if percent: flush_code()
                prose.append(re.sub(r'^;;+ ?', '', st)); continue
            if st.startswith(';') and not percent: continue
            if not st:
                if prose: prose.append('')
                if code and not percent and d == 0: flush_code()
                if percent and code: code.append(ln)
                continue
            flush_prose()
            if not percent and code: flush_code()   # one form per cell: a form starting here ends the last one
        code.append(ln); d, s = scan(ln, d, s)
        if not percent and d <= 0 and not s: flush_code(); d = 0
    flush_prose(); flush_code()
    return blocks

# ───── Markdown, small: headings, paragraphs, lists, fenced code, emphasis, inline code, links

def inline(t):
    out, i = [], 0
    for m in re.finditer(r'`([^`]+)`|\[([^\]]+)\]\(([^)\s]+)\)|\*\*([^*]+)\*\*|\*([^*]+)\*|_([^_]+)_', t):
        out.append(html.escape(t[i:m.start()])); i = m.end()
        if m.group(1) is not None: out.append(f'<code>{html.escape(m.group(1))}</code>')
        elif m.group(2) is not None:
            u = m.group(3)
            if re.match(r'(https?:|mailto:|#|/|\./|[\w.-]+(/|$))', u) and not u.lower().startswith('javascript:'):
                out.append(f'<a href="{html.escape(u)}">{inline(m.group(2))}</a>')
            else: out.append(html.escape(m.group(0)))
        elif m.group(4) is not None: out.append(f'<strong>{inline(m.group(4))}</strong>')
        else: out.append(f'<em>{inline(m.group(5) or m.group(6))}</em>')
    out.append(html.escape(t[i:]))
    return ''.join(out)

def markdown(md):
    out, para, lst, fence = [], [], None, None
    def endp():
        if para: out.append(f'<p>{inline(" ".join(para))}</p>'); para.clear()
    def endl():
        nonlocal lst
        if lst: out.append(f'<{lst[0]}>' + ''.join(f'<li>{inline(x)}</li>' for x in lst[1]) + f'</{lst[0]}>'); lst = None
    for ln in md.split('\n'):
        if fence is not None:
            if ln.strip().startswith('```'): out.append(f'<pre><code>{html.escape(chr(10).join(fence))}</code></pre>'); fence = None
            else: fence.append(ln)
            continue
        if ln.strip().startswith('```'): endp(); endl(); fence = []; continue
        m = re.match(r'(#{1,6})\s+(.*)', ln)
        if m:
            endp(); endl(); lvl = max(2, len(m.group(1)))
            slug = re.sub(r'[^a-z0-9]+', '-', m.group(2).lower()).strip('-')
            out.append(f'<h{lvl} id="{slug}">{inline(m.group(2))}</h{lvl}>'); continue
        m = re.match(r'\s*(?:([-*])|(\d+)[.)])\s+(.*)', ln)
        if m:
            endp(); kind = 'ul' if m.group(1) else 'ol'
            if lst and lst[0] != kind: endl()
            if not lst: lst = (kind, [])
            lst[1].append(m.group(3)); continue
        if not ln.strip(): endp(); endl(); continue
        if lst and ln.startswith('  '): lst[1][-1] += ' ' + ln.strip(); continue
        endl(); para.append(ln.strip())
    if fence is not None: out.append(f'<pre><code>{html.escape(chr(10).join(fence))}</code></pre>')
    endp(); endl()
    return '\n'.join(out)

# ───── Values: a printed value, read just far enough to see a table or #html. Anything else stays text.

def read_printed(s):
    """Parse printed Lunula into ('vec'|'map'|'list'|'tag'|'str'|'atom', ...) with each node's source text, or None."""
    i = 0
    def ws():
        nonlocal i
        while i < len(s) and s[i] in ' \t\n,': i += 1
    def val():
        nonlocal i
        ws()
        if i >= len(s): raise ValueError
        start = i; c = s[i]
        if c in '[({':
            close = {'[': ']', '(': ')', '{': '}'}[c]; i += 1; items = []
            while True:
                ws()
                if i >= len(s): raise ValueError
                if s[i] == close: i += 1; break
                items.append(val())
            kind = {'[': 'vec', '(': 'list', '{': 'map'}[c]
            if kind == 'map' and len(items) % 2: raise ValueError
            return (kind, items, s[start:i])
        if c == '"':
            i += 1; buf = []
            while i < len(s) and s[i] != '"':
                if s[i] == '\\' and i + 1 < len(s):
                    e = s[i + 1]; buf.append({'n': '\n', 't': '\t', 'r': '\r', '0': '\0'}.get(e, e)); i += 2
                else: buf.append(s[i]); i += 1
            if i >= len(s): raise ValueError
            i += 1
            return ('str', ''.join(buf), s[start:i])
        if c == '#' and i + 1 < len(s) and s[i + 1] not in '#"{':
            i += 1
            while i < len(s) and s[i] not in ' \t\n,[](){}"': i += 1
            tag = s[start + 1:i]; j = i; ws()
            if i < len(s) and s[i] not in ')]}':
                v = val(); return ('tag', (tag, v), s[start:i])
            i = j; return ('atom', s[start:i], s[start:i])
        while i < len(s) and s[i] not in ' \t\n,[](){}': i += 1
        if i == start: raise ValueError
        return ('atom', s[start:i], s[start:i])
    try:
        v = val(); ws()
        return v if i == len(s) else None
    except (ValueError, RecursionError):
        return None

def render_value(r):
    """HTML for a printed value: a table, trusted HTML, or text."""
    v = read_printed(r)
    if v and v[0] == 'tag' and v[1][0] == 'html' and v[1][1][0] == 'str':
        return f'<div class="html">{v[1][1][1]}</div>'
    if v and v[0] == 'vec' and v[1] and all(x[0] == 'map' for x in v[1]):
        rows = [[(x[1][j], x[1][j + 1]) for j in range(0, len(x[1]), 2)] for x in v[1]]
        keys = [k[2] for k, _ in rows[0]]
        if keys and all(sorted(k[2] for k, _ in row) == sorted(keys) for row in rows) and len(rows) <= 1000:
            def td(x):
                n = x[0] == 'atom' and re.match(r'-?[\d.]+(e[-+]?\d+)?$', x[1])
                return f'<td{" class=n" if n else ""}>{html.escape(x[1] if x[0] == "str" else x[2])}</td>'
            head = ''.join(f'<th>{html.escape(k.lstrip(":"))}</th>' for k in keys)
            body = ''.join('<tr>' + ''.join(td(dict((k[2], val) for k, val in row)[key]) for key in keys) + '</tr>' for row in rows)
            return f'<div class="tbl"><table><thead><tr>{head}</tr></thead><tbody>{body}</tbody></table></div><span class="v sr">{html.escape(r)}</span>'
    return f'<span class="v">{html.escape(r)}</span>'

def show(res):
    o = ''.join(f'<span class="p">{html.escape(s)}</span>\n' for s in res['out'])
    r = res['r']
    return o + (f'<span class="e">{html.escape(r[1:])}</span>' if r.startswith('!') else render_value(r))

# ───── The page

EXTRA_CSS = """
.cell .html{font-family:Literata,Georgia,serif}
.cell .tbl{margin:4px 0}
.v.sr{position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%)}
.cell.hide-code textarea,.cell.hide-code .bar{display:none}
.cell.hide-code details textarea{display:block}
.cell details{border-bottom:1px solid var(--rule)}
.cell summary{padding:6px 14px;font-size:13px;color:var(--mute);cursor:pointer}
.cell.hide-result output{display:none}
main pre{background:var(--cell);padding:12px 14px;border-radius:8px;overflow-x:auto;font-size:14.5px}
main h2{margin-top:40px}
.nb-file{font-size:14px;color:var(--mute)}
"""

SCRIPT = r"""
{
const status = document.getElementById('status');
const cells = [...document.querySelectorAll('.cell')];
const engineSrc = document.getElementById('engine').textContent;
const workerSrc = engineSrc + `
;let ev=null;const out=[];
const ready=Lunula({print:s=>out.push(s),printErr:s=>out.push(s)}).then(m=>{ev=m.cwrap('lunula_eval','string',['string'])});
onmessage=async e=>{await ready;out.length=0;let r,trap=false;try{r=ev(e.data.src)}catch(x){r='!'+String(x);trap=true}postMessage({id:e.data.id,out:out.slice(),r,trap})};`;
const url = URL.createObjectURL(new Blob([workerSrc], {type: 'text/javascript'}));
let worker = null, seq = 0, pending = null, history = [];
const queue = [];
const LIMIT = 8000;
const esc = s => s.replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'})[c]);

// a printed value, read just far enough to see a table or #html (as tools/notebook.py does)
function readPrinted(s) {
  let i = 0;
  const ws = () => { while (i < s.length && ' \t\n,'.includes(s[i])) i++; };
  const delim = ' \t\n,[](){}"';
  function val() {
    ws(); if (i >= s.length) throw 0;
    const start = i, c = s[i];
    if ('[({'.includes(c)) {
      const close = {'[':']','(':')','{':'}'}[c]; i++; const items = [];
      for (;;) { ws(); if (i >= s.length) throw 0; if (s[i] === close) { i++; break; } items.push(val()); }
      const kind = {'[':'vec','(':'list','{':'map'}[c];
      if (kind === 'map' && items.length % 2) throw 0;
      return [kind, items, s.slice(start, i)];
    }
    if (c === '"') {
      i++; let buf = '';
      while (i < s.length && s[i] !== '"') {
        if (s[i] === '\\' && i + 1 < s.length) { const e = s[i+1]; buf += ({n:'\n',t:'\t',r:'\r','0':'\0'})[e] ?? e; i += 2; }
        else buf += s[i++];
      }
      if (i >= s.length) throw 0; i++;
      return ['str', buf, s.slice(start, i)];
    }
    if (c === '#' && i + 1 < s.length && !'#"{'.includes(s[i+1])) {
      i++; while (i < s.length && !delim.includes(s[i])) i++;
      const tag = s.slice(start + 1, i), j = i; ws();
      if (i < s.length && !')]}'.includes(s[i])) { const v = val(); return ['tag', [tag, v], s.slice(start, i)]; }
      i = j; return ['atom', s.slice(start, i), s.slice(start, i)];
    }
    while (i < s.length && !' \t\n,[](){}'.includes(s[i])) i++;
    if (i === start) throw 0;
    return ['atom', s.slice(start, i), s.slice(start, i)];
  }
  try { const v = val(); ws(); return i === s.length ? v : null; } catch (e) { return null; }
}
function renderValue(r) {
  const v = readPrinted(r);
  if (v && v[0] === 'tag' && v[1][0] === 'html' && v[1][1][0] === 'str') return `<div class="html">${v[1][1][1]}</div>`;
  if (v && v[0] === 'vec' && v[1].length && v[1].length <= 1000 && v[1].every(x => x[0] === 'map')) {
    const rows = v[1].map(x => { const m = new Map(); for (let j = 0; j < x[1].length; j += 2) m.set(x[1][j][2], x[1][j+1]); return m; });
    const keys = [...rows[0].keys()], sk = JSON.stringify([...keys].sort());
    if (keys.length && rows.every(m => JSON.stringify([...m.keys()].sort()) === sk)) {
      const td = x => { const n = x[0] === 'atom' && /^-?[\d.]+(e[-+]?\d+)?$/.test(x[1]); return `<td${n ? ' class=n' : ''}>${esc(x[0] === 'str' ? x[1] : x[2])}</td>`; };
      return `<div class="tbl"><table><thead><tr>${keys.map(k => `<th>${esc(k.replace(/^:/, ''))}</th>`).join('')}</tr></thead><tbody>${rows.map(m => '<tr>' + keys.map(k => td(m.get(k))).join('') + '</tr>').join('')}</tbody></table></div><span class="v sr">${esc(r)}</span>`;
    }
  }
  return `<span class="v">${esc(r)}</span>`;
}
function show(o, res) {
  const lines = res.out.map(s => `<span class="p">${esc(s)}</span>\n`).join('');
  o.innerHTML = lines + (res.r.startsWith('!') ? `<span class="e">${esc(res.r.slice(1))}</span>` : renderValue(res.r));
}
function start() {
  worker = new Worker(url);
  worker.onmessage = e => {
    const job = pending; pending = null;
    if (!job || job.id !== e.data.id) return;
    clearTimeout(job.timer);
    if (!e.data.r.startsWith('!') && !job.replay) history.push(job.src);
    if (job.done) job.done(e.data);
    if (e.data.trap) { worker.terminate(); const rest = queue.splice(0); start(); queue.push(...rest); }
    pump();
  };
  worker.onerror = () => { status.textContent = 'The interpreter could not start in this browser.'; };
  queue.unshift(...history.map(src => ({src, replay: true})));
}
function pump() {
  if (pending || !queue.length) return;
  const job = pending = queue.shift();
  job.id = ++seq;
  job.timer = setTimeout(() => {
    worker.terminate(); pending = null;
    if (job.done) job.done({out: [], r: '!stopped after ' + LIMIT / 1000 + ' s; the session was restarted with the cells that ran before it'});
    const rest = queue.splice(0);
    start(); queue.push(...rest); pump();
  }, job.replay ? 60000 : LIMIT);
  worker.postMessage({id: job.id, src: job.src});
}
function run(cell) {
  const o = cell.querySelector('output');
  o.classList.add('busy');
  queue.push({src: cell.querySelector('textarea').value, done: res => { o.classList.remove('busy'); show(o, res); }});
  pump();
}
for (const cell of cells) {
  const ta = cell.querySelector('textarea');
  cell.querySelector('button.run').addEventListener('click', () => run(cell));
  ta.addEventListener('keydown', e => {
    if (e.key === 'Enter' && (e.ctrlKey || e.metaKey) && !e.isComposing) { e.preventDefault(); run(cell); }
  });
}
start();
let first = true;
queue.push({src: '1', done: () => { if (first) { first = false; status.textContent = 'Live: the cells ran again in this page, in order, in one session. Edit a cell and press Run (Ctrl+Enter) to run it against that session.'; } }});
for (const cell of cells) run(cell);
if (window.LIVE) {
  let v = window.LIVE.version;
  setInterval(async () => {
    try { const r = await fetch('/version', {cache: 'no-store'}); const n = await r.text(); if (n !== v) location.reload(); } catch (e) {}
  }, 800);
}
}
"""

def page(path, text, live_version=None):
    blocks = parse(text)
    codes = [b[1] for b in blocks if b[0] == 'code']
    results = iter(run_wasm(codes, timeout=300))
    title = next((re.match(r'#\s+(.*)', ln).group(1) for b in blocks if b[0] == 'prose'
                  for ln in b[1].split('\n') if re.match(r'#\s+', ln)), os.path.basename(path))
    body, k, first_h1 = [], 0, True
    for b in blocks:
        if b[0] == 'prose':
            md = b[1]
            if first_h1 and re.match(r'\s*#\s+', md):            # the first # heading is the page title
                md = re.sub(r'^\s*#\s+.*\n?', '', md, count=1); first_h1 = False
            if md.strip(): body.append(markdown(md))
            continue
        k += 1; code, flags = b[1], b[2]; res = next(results)
        rows = code.count('\n') + 1
        ta = (f'<textarea spellcheck="false" autocapitalize="off" autocomplete="off" rows="{rows}" '
              f'aria-label="Lunula code, cell {k}" id="cell-{k}">{html.escape(code, quote=False)}</textarea>')
        bar = '<div class="bar"><span class="hint">Ctrl+Enter runs</span><button class="run" type="button">Run</button></div>'
        cls = ' '.join(['cell'] + sorted(flags))
        if 'hide-code' in flags: ta, bar = f'<details><summary>Code</summary>{ta}{bar}</details>', ''
        body.append(f'<div class="{cls}">{ta}{bar}<output aria-live="polite">{show(res)}</output></div>')
    live = f'<script>window.LIVE={{version:{json.dumps(live_version)}}}</script>' if live_version is not None else ''
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(title)}</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Literata:opsz,wght@7..72,400;7..72,600&family=JetBrains+Mono:wght@400;600&display=swap" rel="stylesheet">
<style>{tour_style()}{EXTRA_CSS}</style>
</head>
<body>
<header><div class="wrap">
 <div class="name">
  <svg viewBox="0 0 48 48" aria-hidden="true"><circle cx="24" cy="24" r="21" fill="var(--blue)"/><circle cx="33" cy="19" r="18" fill="var(--wash)"/></svg>
  <h1>{inline(title)}</h1>
 </div>
 <p class="nb-file">{html.escape(os.path.basename(path))} · a Lunula notebook</p>
 <p class="status" id="status">The outputs shown were made when the page was built. Starting the interpreter…</p>
</div></header>
<main class="wrap">
{chr(10).join(body)}
</main>
<footer class="wrap">Made with tools/notebook.py from {html.escape(os.path.basename(path))}.</footer>
{live}
<script type="text/plain" id="engine">{engine()}</script>
<script>{SCRIPT}</script>
</body>
</html>
"""

# ───── Live mode

def newest(target):
    if os.path.isfile(target): return target
    best = None
    for d, _, fs in os.walk(target):
        for f in fs:
            if f.endswith('.lun'):
                p = os.path.join(d, f); t = os.path.getmtime(p)
                if not best or t > best[0]: best = (t, p)
    return best[1] if best else None

def serve(target, port):
    state = {'version': '0', 'html': '<!DOCTYPE html><p>No .lun file yet.</p>', 'key': None}
    lock = threading.Lock()
    def rebuild():
        p = newest(target)
        if not p: return
        key = (p, os.path.getmtime(p))
        if key == state['key']: return
        v = str(int(time.time() * 1000))
        try: h = page(p, open(p).read(), live_version=v)
        except Exception as e:
            h = f'<!DOCTYPE html><meta charset="utf-8"><title>error</title><pre>{html.escape(str(e))}</pre><script>window.LIVE={{version:{json.dumps(v)}}};setInterval(async()=>{{try{{const r=await fetch("/version",{{cache:"no-store"}});if(await r.text()!==window.LIVE.version)location.reload()}}catch(e){{}}}},800)</script>'
        with lock: state.update(version=v, html=h, key=key)
        print(f'built {p}', flush=True)
    def watch():
        while True:
            try: rebuild()
            except Exception as e: print('rebuild failed:', e, flush=True)
            time.sleep(0.4)
    rebuild(); threading.Thread(target=watch, daemon=True).start()
    class H(BaseHTTPRequestHandler):
        def do_GET(self):
            with lock: v, h = state['version'], state['html']
            if self.path == '/version': body, ct = v.encode(), 'text/plain'
            elif self.path in ('/', '/index.html'): body, ct = h.encode(), 'text/html; charset=utf-8'
            else: self.send_error(404); return
            self.send_response(200); self.send_header('Content-Type', ct); self.send_header('Cache-Control', 'no-store')
            self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)
        def log_message(self, *a): pass
    srv = ThreadingHTTPServer(('127.0.0.1', port), H)
    print(f'serving {target} at http://127.0.0.1:{port}/', flush=True)
    srv.serve_forever()

def main(argv):
    if not argv or argv[0] in ('-h', '--help'): print(__doc__); return 0
    target = argv[0]
    if '--serve' in argv:
        i = argv.index('--serve'); port = int(argv[i + 1]) if i + 1 < len(argv) else 7878
        serve(target, port); return 0
    if not os.path.isfile(target): sys.exit(f'{target}: not a file (a directory needs --serve)')
    out = argv[argv.index('-o') + 1] if '-o' in argv else re.sub(r'\.lun$', '', target) + '.html'
    open(out, 'w').write(page(target, open(target).read()))
    print(f'wrote {out}')
    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
