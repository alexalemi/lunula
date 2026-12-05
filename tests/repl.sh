#!/bin/sh
# The REPL and the subcommands: numbered inputs (In, Out, *1, *e) and ,commands through a pipe; the subcommands; and, on a terminal 40 columns wide (a pty, with a small terminal emulator to read the screen),
# line editing, long lines that wrap, completion, history recalled with comments in it, ctrl-c and ,edit.
cd "$(dirname "$0")/.."; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT; bad=0
want() { case "$2" in *"$3"*) ;; *) echo "repl: $1: want [$3] in [$2]"; bad=1;; esac; }
out=$(printf '(def x 41)\n(+ x\n 1)\n*1\n(In 2)\n(Out 2)\n(/ 1 :a)\n(:error *e)\n,rerun 2\n,who\n,save %s/s.lun\n(def Out 5)\n(+ 1 1)\n(Out 10)\n' "$d" | ./lunula 2>&1)
want "results" "$out" '42
42
"(+ x\n 1)"
42'
want "*e" "$out" ':type'
want ",rerun" "$out" '8> (+ x'
want ",who" "$out" 'x'
want ",save" "$(cat "$d/s.lun")" '(def x 41)'
want "Out rebuilt after (def Out 5)" "$out" '2
2'
mkdir "$d/bin"; printf '#!/bin/sh\necho "$@" >> "%s/log"\nfor f; do :; done\nprintf "(def zz 7)\\n" >> "$f"\n' "$d" > "$d/bin/vi"; chmod +x "$d/bin/vi"
printf ';; h\n\n(defn hh []\n  1)\n' > "$d/f.lun"
out=$(printf ',edit %s/new.lun\nzz\n,load %s/f.lun\n,edit hh\n(hh)\n' "$d" "$d" | EDITOR="$d/bin/vi" VISUAL= ./lunula 2>&1)
want ",edit FILE made and ran it" "$out" "loaded $d/new.lun
7"
want ",edit NAME opened its file at its line" "$(cat "$d/log")" "+3 $d/f.lun"
o=$(./lunula --bogus 2>&1); [ $? = 2 ] || { echo "repl: an unknown option should exit 2"; bad=1; }; want "an unknown option" "$o" "lunula help"
printf '(defn main [] (*println* *args*))\n' > "$d/a.lun"
want "a file" "$(./lunula "$d/a.lun" p q)" '["p" "q"]'
want "run -O" "$(./lunula run -O "$d/a.lun" r)" '["r"]'
want "eval" "$(./lunula eval '(+ 1 2)')$(./lunula -e '(+ 2 2)')" '34'
want "hash" "$(./lunula hash "$d/a.lun")" "$d/a.lun"
./lunula build "$d/a.lun" "$d/a" >/dev/null 2>&1 && want "build" "$("$d/a" z)" '["z"]' || { echo "repl: build failed"; bad=1; }
want "help" "$(./lunula help)" 'lunula notebook'
want "(def In 5) then ,hist" "$(printf '(def In 5)\n,hist\n' | ./lunula 2>&1; echo rc=$?)" 'rc=0'
command -v python3 >/dev/null || { [ $bad = 0 ] && echo "repl: ok (no python3: the terminal part was skipped)"; exit $bad; }
printf '#!/bin/sh\nprintf "(defn sq [x]\\n  (* x x x))\\n" > "$1"\n' > "$d/ed.sh"; chmod +x "$d/ed.sh"
python3 - "$d" <<'E' || bad=1
import os, pty, sys, time, select, fcntl, termios, struct, re, unicodedata
d = sys.argv[1]; COLS = 40
env = dict(os.environ, XDG_STATE_HOME=d + '/st', EDITOR=d + '/ed.sh', VISUAL='', TERM='xterm')
pid, fd = pty.fork()
if pid == 0:
    os.execve('./lunula', ['lunula'], env)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 50, COLS, 0, 0))
scr = [[' '] * COLS for _ in range(200)]; row = col = 0; wrap = False; raw = []
def feed(s):
    global row, col, wrap
    i = 0
    while i < len(s):
        c = s[i]
        if c == '\x1b':
            m = re.match(r'\x1b\[([\d;?]*)([A-Za-z~])', s[i:])
            if not m: i += 1; continue
            if m.group(2) == 'm': i += len(m.group(0)); continue      # colours
            n = int((m.group(1).lstrip('?').split(';')[0]) or 1); k = m.group(2); wrap = False
            if k == 'A': row = max(0, row - n)
            elif k == 'B': row += n
            elif k == 'C': col = min(COLS - 1, col + n)
            elif k == 'J':
                scr[row][col:] = [' '] * (COLS - col)
                for r in range(row + 1, len(scr)): scr[r] = [' '] * COLS
            elif k == 'K': scr[row][col:] = [' '] * (COLS - col)
            elif k == 'H': row = col = 0
            i += len(m.group(0)); continue
        if c == '\r': col = 0; wrap = False
        elif c == '\n': row += 1; wrap = False
        elif c >= ' ':
            w = 2 if unicodedata.east_asian_width(c) in 'WF' else 1
            if wrap or col + w > COLS: row += 1; col = 0; wrap = False
            scr[row][col] = c
            if w == 2: scr[row][col + 1] = ''
            if col + w >= COLS: col = COLS - 1; wrap = True
            else: col += w
        i += 1
def rd(t=0.5):
    end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            try: t = os.read(fd, 65536).decode('utf8', 'replace'); raw.append(t); feed(t)
            except OSError: return
def send(s, t=0.5): os.write(fd, s.encode()); rd(t)
def screen(): return '\n'.join(''.join(r).rstrip() for r in scr).strip()
rd(1)
long = '(+ 1000000 2000000 3000000 4000000 5000000)'
send(long[:-1] + '\x1b[D\x1b[C)\r')                 # wraps at 40 columns; the cursor moves over the wrap
send('(count "aλ\x7fb")\r')                    # a two-byte character, then backspace
send('(str/jo\t "-" [1 2])\r')                       # completion
send('(+ 1 ; one\r 2)\r')                            # a comment inside a form
send('\x1b[A\r')                                     # recalled: one line, the comment gone, the same value
send('(+ 1\x03')                                     # ctrl-c
send(',edit sq\r', 1.5)
send('(sq 3)\r')
send('(defn cube [x]\r(* x x x))\r')                 # Enter in an open form: a new line, indented
send('(cube 5)\r')
send('(+ 100 (* 2 3\x1b\r')                         # Alt-Enter adds the closers
send('\x1b[200~(+ 10\r20)\x1b[201~\r')               # a paste keeps its line breaks; Enter runs it
send('(count "日日日日日日日日日日日日日日日日日日日日日日日日日日日日日日")\r')   # wide characters: two columns each
send('(def s2 "a  \rb")\r(count s2)\r')                 # Enter in a string keeps the spaces before it
send('\x1b[200~"x\x1b[31mR\x1by"\x1b[201~\x03')         # a paste cannot send escapes to the terminal
send('[:k "s" 12]\x1b[D\x03')                       # the bracket at the cursor is matched; ctrl-c drops it
send('\x04', 0.5)
for _ in range(100):
    if os.waitpid(pid, os.WNOHANG)[0]: break
    time.sleep(0.1)
else: os.kill(pid, 9); print('repl (terminal): did not exit'); sys.exit(1)
s = screen(); ok = True
def need(what, cond):
    global ok
    if not cond: print('repl (terminal): ' + what); ok = False
need('the long line drawn once', s.count('1000000 2000000') == 1)
need('its value', '15000000' in s)
need('backspace over a two-byte character', '\n2\n' in s)
need('completion', '"1-2"' in s)
need('a form with a comment, typed and recalled', s.count('\n3\n') == 2)
need(',edit ran the edited definition', '\n27' in s)
need('the new line indented under defn', '  (* x x x))' in s and '\n125' in s)
need('Alt-Enter closed the form', '\n106' in s)
need('a paste with a line break', '\n30' in s)
need('wide characters drawn once', s.count('(count "日日') == 1 and '\n30\n' in s)
need('spaces kept in a string', '\n5\n' in s)
need('no escape from a paste', '"x[31mRy"' in s)
r = ''.join(raw)
need('colours: keyword, string, number', '\x1b[36m:k' in r and '\x1b[32m"s"' in r and '\x1b[33m12' in r)
need('the matched brackets reversed', r.count('\x1b[1;7m') >= 2)
if not ok: print(s)
sys.exit(0 if ok else 1)
E
[ $bad = 0 ] && echo "repl: ok"; exit $bad
