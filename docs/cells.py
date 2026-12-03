"""What the tour and the notebook share: running cells in the WebAssembly build, and the engine to inline in a page."""
import json, os, re, subprocess
D = os.path.dirname(os.path.abspath(__file__)); R = os.path.dirname(D)
ENGINE = f'{R}/web/lunula.js'
RUNNER = """const L=require(process.argv[1]);let out=[];
L({print:s=>out.push(s),printErr:s=>out.push(s)}).then(m=>{const ev=m.cwrap('lunula_eval','string',['string']);
const srcs=JSON.parse(require('fs').readFileSync(0,'utf8'));const res=srcs.map(s=>{out=[];const r=ev(s);return {out:out.slice(),r}});console.log(JSON.stringify(res))})"""

def run_wasm(srcs, timeout=120):
    """Run each source in order in one session. Each result is {out: printed lines, r: printed value, or '!' + error}."""
    if not srcs: return []
    p = subprocess.run(['node', '-e', RUNNER, ENGINE], input=json.dumps(srcs), capture_output=True, text=True, timeout=timeout)
    if p.returncode: raise RuntimeError(f'the WebAssembly session failed: {p.stderr[-2000:]}')
    return json.loads(p.stdout)

def engine():
    """web/lunula.js, ready to inline in a <script type="text/plain">."""
    eng = open(ENGINE).read()
    assert '</script' not in eng.lower()
    return eng

def tour_style():
    """The tour's stylesheet, so other pages look like it."""
    src = open(f'{D}/tutorial.src.html').read()
    return re.search(r'<style>(.*?)</style>', src, re.S).group(1)
