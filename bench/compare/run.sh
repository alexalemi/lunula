#!/usr/bin/env bash
# Build and time every program in every language. Usage:
#   bench/compare/run.sh [prog ...]          (default: empty fib loop trees map sieve)
# Env: LUNULA (binary, default ../../lunula), OUT (build dir), RUNS (default 5),
#      SLOW_RUNS (for runs over ~3 s, default 3), SKIP_JVM=1 to skip Clojure on the JVM.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
LUNULA=$(realpath "${LUNULA:-$HERE/../../lunula}")
OUT=${OUT:-${TMPDIR:-/tmp}/lunula-compare}
RUNS=${RUNS:-5}; SLOW_RUNS=${SLOW_RUNS:-3}
export LN_CACHE=${LN_CACHE:-$OUT/cache} LN_HOME=${LN_HOME:-$(dirname "$LUNULA")}
mkdir -p "$OUT/json" "$LN_CACHE"
PROGS=${*:-empty fib loop trees map sieve}
RES=$OUT/results.tsv; : > "$RES"

# best wall time in ms of a command, after one warmup run; checks its output against C's
time_cmd() { # label prog cmd...
  local label=$1 prog=$2; shift 2
  local out; out=$("$@" 2>/dev/null | tr -s ' \n' ' ' | sed 's/ $//') || { printf '%s\t%s\tFAIL\n' "$prog" "$label" >> "$RES"; return; }
  if [[ "$out" != "$(cat "$OUT/$prog.expected")" ]]; then
    printf '%s\t%s\tWRONG(%s)\n' "$prog" "$label" "$out" >> "$RES"; return; fi
  local s; s=$( { /usr/bin/time -f %e "$@" >/dev/null; } 2>&1 | tail -1)
  local n=$RUNS; awk "BEGIN{exit !($s > 3)}" && n=$SLOW_RUNS
  hyperfine -N -w 0 -r "$n" --export-json "$OUT/json/$prog.$label.json" -- "$(printf '%q ' "$@")" >/dev/null 2>&1
  local ms; ms=$(python3 -c "import json,sys;r=json.load(open(sys.argv[1]))['results'][0];print(round(min(r['times'])*1000,1))" "$OUT/json/$prog.$label.json")
  printf '%s\t%s\t%s\n' "$prog" "$label" "$ms" | tee -a "$RES"
}

for p in $PROGS; do
  d=$HERE/$p
  gcc -O2 -o "$OUT/$p.c.bin" "$d/$p.c"
  "$OUT/$p.c.bin" | tr -s ' \n' ' ' | sed 's/ $//' > "$OUT/$p.expected"
  "$LUNULA" build "$d/$p.lun" "$OUT/$p.lun.bin"
  raco make -v "$d/$p.rkt" >/dev/null
  GUILE_AUTO_COMPILE=1 guile "$d/$p.guile.scm" >/dev/null 2>&1 || true   # fill guile's compile cache

  time_cmd c-gcc-O2      $p "$OUT/$p.c.bin"
  time_cmd lunula        $p "$LUNULA" "$d/$p.lun"
  time_cmd lunula-O      $p "$LUNULA" -O "$d/$p.lun"
  time_cmd lunula-c      $p "$OUT/$p.lun.bin"
  time_cmd chez          $p scheme --script "$d/$p.chez.ss"
  time_cmd racket        $p racket "$d/$p.rkt"
  time_cmd guile         $p guile "$d/$p.guile.scm"
  time_cmd janet         $p janet "$d/$p.janet"
  time_cmd python3       $p python3 "$d/$p.py"
  time_cmd pypy3         $p pypy3 "$d/$p.py"
  time_cmd luajit        $p luajit "$d/$p.lua"
  time_cmd luajit-joff   $p luajit -joff "$d/$p.lua"
  if [[ -e $d/$p.ml ]] && command -v ocamlopt >/dev/null; then ocamlopt -O3 -o "$OUT/$p.ml.bin" "$d/$p.ml" 2>/dev/null || ocamlopt -o "$OUT/$p.ml.bin" "$d/$p.ml"; time_cmd ocaml $p "$OUT/$p.ml.bin"; fi
  time_cmd bb            $p bb "$d/$p.clj"
  for v in "$d/$p"-persistent.clj; do [[ -e $v ]] && time_cmd bb-persistent $p bb "$v"; done
  if [[ -z ${SKIP_JVM:-} ]]; then
    time_cmd clojure-jvm   $p clojure -M "$d/$p.clj"
    for v in "$d/$p.clj" "$d/$p"-persistent.clj; do
      [[ -e $v ]] || continue
      lab=clojure-warm; [[ $v == *persistent* ]] && lab=clojure-warm-persistent
      # in one JVM: 3 warmup + 10 timed calls of (run), best of the 10
      ms=$(NOMAIN=1 clojure -M -e "(load-file \"$v\")" -e '
        (dotimes [_ 3] (run))
        (let [ts (for [_ (range 10)] (let [t (System/nanoTime)] (run) (/ (- (System/nanoTime) t) 1e6)))]
          (println (format "%.1f" (apply min ts))))' 2>/dev/null | tail -1)
      printf '%s\t%s\t%s\n' "$p" "$lab" "$ms" | tee -a "$RES"
    done
  fi
done
echo "results in $RES"
