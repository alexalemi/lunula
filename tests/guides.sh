#!/bin/sh
# Check the code in the guides for programmers coming from other languages (docs/from-*.md), the PEG page (docs/peg.md) and the cheat sheet
# (docs/cheatsheet.typ, whose ```lunula blocks are Typst raw blocks).
#
# Every fenced ```lunula block runs as its own program (on stdin, as at the REPL: io is in scope), in a fresh process and a fresh
# temporary directory. So does every hidden block written as an HTML comment that starts
# with `<!-- check` (used to back the idiom tables). Inside a block:
#
#   form ;; => value      the form's value, printed, must equal `value` read and printed
#                         (so map order and commas don't matter); text that does not read,
#                         such as #fn or #memo, is compared as printed
#   form ;; raises :kind  the form must raise an error whose :error is :kind (or, for a
#                         raised value that is not an error map, whose printed form is the text)
#
# The comment may be on the same line as the form or on the line after it; it applies to the
# last complete top-level form before it. A block whose first line is `;; no-check` is skipped.
# Any other error in a block fails it too.
#
#   tests/guides.sh [docs/from-x.md ...]       LUNULA=/path/to/lunula to test another build
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
LUNULA=${LUNULA:-$root/lunula}
case "$LUNULA" in /*) ;; *) LUNULA=$(pwd)/$LUNULA ;; esac
[ $# -gt 0 ] || set -- "$root"/docs/from-*.md "$root"/docs/peg.md "$root"/docs/cheatsheet.typ
export LUNULA
# the PEG page has every pattern the matcher knows
set -f
for op in $(grep '^static const struct{const char\*s;u8 op;}pegname' "$root/lunula.c" | grep -oE '\{"[^"]+",PG_' | cut -d'"' -f2); do
  grep -qF -e "($op" -e "\`$op\`" "$root/docs/peg.md" || { echo "docs/peg.md: nothing about the pattern $op"; exit 1; }
done
set +f
exec python3 - "$@" <<'PY'
import os, re, subprocess, sys, tempfile

LUNULA = os.environ["LUNULA"]

PRELUDE = r'''(defn %guide-show [x] (pr-str x))
(defn %guide-want [w] (try (%guide-show (read-string w)) (catch e w)))
(defn %guide-is [id want got]
  (let [g (%guide-show got)]
    (if (or (= g (%guide-want want)) (= g want)) nil
      (*println* (str "GUIDE-FAIL " id ": got " g " want " want)))))
(defn %guide-raises [id want r]
  (let [got (if (= (r 0) :ok) (str "no error, value " (%guide-show (r 1)))
              (let [e (r 1)] (if (and (map? e) (contains? e :error)) (%guide-show (e :error)) (%guide-show e))))]
    (if (or (= got want) (= got (%guide-want want))) nil
      (*println* (str "GUIDE-FAIL " id ": raised " got " want " want)))))
'''
EPILOGUE = '\n'

def blocks(text):
    """Yield (line, source) for each block to check, and (line, None) for skipped ones."""
    for m in re.finditer(r'^```lunula[ \t]*\n(.*?)^```[ \t]*$|^<!-- check[ \t]*\n(.*?)^-->', text, re.S | re.M):
        src = m.group(1) if m.group(1) is not None else m.group(2)
        line = text.count('\n', 0, m.start()) + 2
        if src.lstrip().startswith(';; no-check'):
            yield line, None
        else:
            yield line, src

PENDING = re.compile(r"^['`~@&]*(#[A-Za-z][^\s]*)?$")
EXPECT = re.compile(r';;\s*(=>|raises)\s*(.*?)\s*$')

def forms(src):
    """Split source into top-level items: ('form', start, end) and ('expect', kind, text)."""
    out, i, n, depth, start = [], 0, len(src), 0, None
    def close(end):
        nonlocal start
        out.append(('form', start, end)); start = None
    while i < n:
        c = src[i]
        if c == ';':
            j = src.find('\n', i); j = n if j < 0 else j
            m = EXPECT.match(src[i:j])
            if depth == 0 and start is not None: close(i)
            if m and depth == 0: out.append(('expect', m.group(1), m.group(2)))
            i = j; continue
        if c == '"' or src.startswith('#"', i):
            raw = c == '#'
            if start is None: start = i
            i += 2 if raw else 1
            while i < n and src[i] != '"':
                i += 2 if (src[i] == '\\' and not raw) else 1
            i += 1
            if depth == 0: close(i)
            continue
        if c in '([{':
            if start is None: start = i
            depth += 1; i += 1; continue
        if c in ')]}':
            depth -= 1; i += 1
            if depth == 0: close(i)
            continue
        if c.isspace() or c == ',':
            if depth == 0 and start is not None and not PENDING.match(src[start:i]): close(i)
            i += 1; continue
        if start is None: start = i
        i += 1
    if start is not None: close(n)
    return out

def lstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'

def program(src, where):
    items, parts, last, checks = forms(src), [], None, 0
    for it in items:
        if it[0] == 'form':
            if last is not None: parts.append(last)
            last = src[it[1]:it[2]]
        else:
            if last is None: raise SystemExit(f'{where}: ;; {it[1]} with no form before it')
            checks += 1
            ident = lstr(f'{where} check {checks}')
            if it[1] == '=>':
                parts.append(f'(%guide-is {ident} {lstr(it[2])} {last})')
            else:
                parts.append(f'(%guide-raises {ident} {lstr(it[2])} (try [:ok (eval (quote {last}))] (catch e [:raised e])))')
            last = None
    if last is not None: parts.append(last)
    return PRELUDE + '\n'.join(parts) + EPILOGUE, checks

total_fail = 0
for path in sys.argv[1:]:
    text = open(path, encoding='utf-8').read()
    name = os.path.relpath(path)
    ran = skipped = checks = failed = 0
    for line, src in blocks(text):
        if src is None:
            skipped += 1; continue
        where = f'{name}:{line}'
        prog, c = program(src, where)
        checks += c; ran += 1
        with tempfile.TemporaryDirectory(prefix='lunula-guide-') as d:
            f = os.path.join(d, 'block.lun')
            open(f, 'w', encoding='utf-8').write(prog)
            try:
                r = subprocess.run([LUNULA, "-"], stdin=open(f), cwd=d, capture_output=True, text=True, timeout=60)
                out, code = r.stdout + r.stderr, r.returncode
            except subprocess.TimeoutExpired:
                out, code = 'timed out after 60 s', -1
        bad = [l for l in out.splitlines() if l.startswith('GUIDE-FAIL')]
        if code != 0 or bad:
            failed += 1
            print(f'FAIL {where}')
            for l in (bad or out.strip().splitlines()[-6:]): print('   ', l)
    status = 'ok' if failed == 0 and ran > 0 else 'FAIL'
    if ran == 0: print(f'FAIL {name}: no blocks checked')
    print(f'{name}: {status}: {ran} blocks, {checks} checked values, {skipped} skipped, {failed} failed')
    if status != 'ok': total_fail += 1
sys.exit(1 if total_fail else 0)
PY
