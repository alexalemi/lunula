#!/bin/sh
# The tree-sitter grammar (editors/tree-sitter-lunula) against the reader, and the Neovim indent against lunula fmt.
# Needs a C compiler and nvim; says so and passes without nvim. With the tree-sitter CLI on PATH it also checks that
# src/ was generated from grammar.js, and runs the corpus.
set -e
cd "$(dirname "$0")/.."
command -v nvim >/dev/null 2>&1 || { echo "treesitter: skipped (no nvim)"; exit 0; }
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
mkdir -p "$d/rtp/parser"
${CC:-cc} -shared -fPIC -O2 -w -Ieditors/tree-sitter-lunula/src -o "$d/rtp/parser/lunula.so" editors/tree-sitter-lunula/src/parser.c
cp -r editors/nvim/* "$d/rtp/"
git ls-files '*.lun' > "$d/files"
# each file: no ERROR, and as many top-level forms as the reader reads
cat > "$d/count.lua" <<'E'
local out = {}
for _, f in ipairs(vim.fn.readfile(vim.env.FILES)) do
  local root = vim.treesitter.get_string_parser(table.concat(vim.fn.readfile(f), "\n"), "lunula"):parse()[1]:root()
  local n = 0
  for c in root:iter_children() do if c:named() and c:type() ~= "comment" and c:type() ~= "shebang" then n = n + 1 end end
  table.insert(out, f .. " " .. (root:has_error() and "ERROR" or n))
end
vim.fn.writefile(out, vim.env.OUT)
E
FILES="$d/files" OUT="$d/ts" nvim --headless -n -u NONE --cmd "set rtp^=$d/rtp" -c "luafile $d/count.lua" -c 'qa!' >/dev/null 2>&1
printf '(defn main [] (doseq [f (str/split (str/trim (*slurp* (*getenv* "FILES"))) "\\n")]\n  (*println* f (count (read-forms (*slurp* f))))))\n' > "$d/count.lun"
FILES="$d/files" ./lunula "$d/count.lun" > "$d/ln"
diff "$d/ts" "$d/ln" > "$d/diff" || { echo "treesitter: the parse differs from the reader:"; head -20 "$d/diff"; exit 1; }
# indent: what fmt lays out, with its indentation taken away, comes back the same
bad=0
for f in tools/notebook.lun tools/fmt.lun site/build.lun experiments/sicm/ch1.lun experiments/sicp/ch5-regsim.lun tests/core.lun; do
  ./lunula fmt < "$f" > "$d/fmt.lun"; sed 's/^[ 	]*//' "$d/fmt.lun" > "$d/ind.lun"
  nvim --headless -n -u NONE --cmd "set rtp^=$d/rtp" -c 'filetype plugin indent on' -c 'syntax on' -c 'edit!' "$d/ind.lun" -c 'normal! gg=G' -c 'wq' >/dev/null 2>&1
  diff "$d/ind.lun" "$d/fmt.lun" > "$d/diff" || { echo "treesitter: indent differs from fmt in $f:"; head -10 "$d/diff"; bad=1; }
done
if command -v tree-sitter >/dev/null 2>&1; then
  (cd editors/tree-sitter-lunula && cp src/parser.c "$d/parser.c" && tree-sitter generate --abi 14 >/dev/null 2>&1 && cmp -s src/parser.c "$d/parser.c") \
    || { echo "treesitter: src/parser.c is not what grammar.js generates (run tree-sitter generate --abi 14)"; bad=1; }
  (cd editors/tree-sitter-lunula && tree-sitter test >/dev/null 2>&1) || { echo "treesitter: the corpus fails"; bad=1; }
fi
[ $bad = 0 ] && echo "treesitter: ok"
exit $bad
