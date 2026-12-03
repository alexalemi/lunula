#!/usr/bin/env python3
"""Build docs/tutorial.html: run every <lun> cell (in the WebAssembly build, in order, one session;
<lun native> cells with the lunula binary), bake the outputs in, and inline the engine."""
import html, os, re, subprocess, sys, tempfile
D = os.path.dirname(os.path.abspath(__file__)); R = os.path.dirname(D)
sys.dont_write_bytecode = True
sys.path.insert(0, D)
from cells import run_wasm, engine
src = open(f'{D}/tutorial.src.html').read()
CELL = r'<lun( native| error)?>(.*?)</lun>'   # error: an example of a mistake; it must raise
cells = [(m.group(1) == ' native', html.unescape(m.group(2))) for m in re.finditer(CELL, src, re.S)]
live = run_wasm([c for n, c in cells if not n])
def native(code):
    with tempfile.NamedTemporaryFile('w', suffix='.lun', delete=False) as f: f.write(code)
    p = subprocess.run([f'{R}/lunula', f.name], capture_output=True, text=True, timeout=120); os.unlink(f.name)
    if p.returncode: sys.exit(f'native cell failed: {p.stderr}\n{code}')
    return {'out': p.stdout.rstrip('\n').split('\n'), 'r': None}
def show(res):
    o = ''.join(f'<span class="p">{html.escape(s)}</span>\n' for s in res['out'])
    r = res['r']
    if r is None: return o.rstrip('\n')
    return o + (f'<span class="e">{html.escape(r[1:])}</span>' if r.startswith('!') else f'<span class="v">{html.escape(r)}</span>')
it = iter(live); k = 0; bad = []
def cell(m):
    global k
    k += 1; nat = m.group(1) == ' native'; want_err = m.group(1) == ' error'; code = html.unescape(m.group(2))
    res = native(code) if nat else next(it)
    raised = bool(res['r'] and res['r'].startswith('!'))
    if raised != want_err: bad.append((k, res['r'] if raised else 'nothing (an error cell must raise)', code[:60]))
    rows = code.count('\n') + 1
    if nat:
        bar = '<div class="bar"><span class="hint">Runs with the lunula binary, not in the browser</span></div>'
        ta = f'<textarea readonly spellcheck="false" rows="{rows}" aria-label="Lunula code, example {k}" id="cell-{k}">'
    else:
        hint = 'A mistake on purpose: read the error, then fix it' if want_err else 'Ctrl+Enter runs'
        bar = f'<div class="bar"><span class="hint">{hint}</span><button class="run" type="button">Run</button></div>'
        ta = f'<textarea spellcheck="false" autocapitalize="off" autocomplete="off" rows="{rows}" aria-label="Lunula code, example {k}" id="cell-{k}">'
    return f'<div class="cell{" native" if nat else " mistake" if want_err else ""}">{ta}{html.escape(code, quote=False)}</textarea>{bar}<output aria-live="polite">{show(res)}</output></div>'
out = re.sub(CELL, cell, src, flags=re.S)
out = out.replace('/*ENGINE*/', engine())
open(f'{D}/tutorial.html', 'w').write(out)
for b in bad: print('cell %d: %s   %s' % b)
if bad: sys.exit(1)
print(f'{k} cells, {len(out)} bytes')
