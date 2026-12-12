-- Tree-sitter (editors/tree-sitter-lunula: make install compiles the parser into the site directory): highlighting
-- from the parse, folds (zc, zo with foldmethod=expr), and vim-sexp's tree-sitter mode. `vim.g.lunula_treesitter = false`
-- keeps the regex syntax.
if vim.g.lunula_treesitter ~= false and pcall(vim.treesitter.language.add, "lunula") then
  pcall(vim.treesitter.start, 0, "lunula")
  vim.wo[0][0].foldexpr = "v:lua.vim.treesitter.foldexpr()"
end

-- Conjure (if installed) talks to `lunula nrepl`: with no .nrepl-port here, it starts one itself.
-- The Clojure client's printing and namespace helpers don't apply to Lunula, so they are off for these buffers.
local b = vim.b
b["conjure#client#clojure#nrepl#connection#auto_repl#cmd"] = "lunula nrepl $port"
b["conjure#client#clojure#nrepl#connection#auto_repl#hidden"] = true
b["conjure#client#clojure#nrepl#eval#pretty_print"] = false
b["conjure#client#clojure#nrepl#eval#auto_require"] = false

-- A .nrepl-port left by a server that is gone (killed before it could remove it) makes Conjure try that
-- port, fail, and never start its own server. If nothing answers on the port Conjure would find, remove the file.
local function stale_port_file()
  for _, dir in ipairs({ vim.fn.expand("%:p:h"), vim.fn.getcwd() }) do
    local f = vim.fs.find(".nrepl-port", { upward = true, path = dir, type = "file" })[1]
    if f then return f end
  end
end
local pf = stale_port_file()
local port = pf and tonumber((vim.fn.readfile(pf, "", 1)[1] or ""):match("%d+") or "")
if pf and port and vim.uv then
  -- live if anything answers on either loopback address
  local answers = function(host)
    local tcp, state = vim.uv.new_tcp(), nil
    local ok = pcall(tcp.connect, tcp, host, port, function(err) state = err and "dead" or "live" end)
    if ok then vim.wait(300, function() return state ~= nil end, 10) end
    if not tcp:is_closing() then tcp:close() end
    return state
  end
  local a = answers("127.0.0.1")
  if a == "dead" and answers("::1") == "dead" then os.remove(pf) end
end

-- Conjure sets up its buffer commands and keys on FileType, for the filetypes it knew when it loaded. Lunula may be added
-- after that (plugin/lunula.lua), so set this buffer up now if Conjure has not.
local ok, mapping = pcall(require, "conjure.mapping")
if ok and vim.fn.exists(":ConjureEvalBuf") ~= 2 then
  pcall(require, "conjure.main")
  if vim.fn.exists(":ConjureEvalBuf") ~= 2 then mapping["on-filetype"]() end
end

-- Parinfer (gpanders/nvim-parinfer, if installed) keeps parentheses in step with indentation. It starts itself only for the
-- filetypes in g:parinfer_filetypes, so start it here when Lunula is not listed there. `vim.g.lunula_parinfer = false`
-- leaves it off; :ParinferToggle switches it per buffer.
if vim.g.lunula_parinfer ~= false and vim.fn.exists(":ParinferOn") == 2 and vim.b.parinfer_enabled == nil then
  local fts = vim.g.parinfer_filetypes
  if type(fts) ~= "table" or not vim.tbl_contains(fts, "lunula") then
    vim.b.parinfer_comment_chars = { ";" }
    pcall(vim.fn["parinfer#init"])
  end
end

-- Tests: <localleader>tj checks, ta fills in, tA writes all, tr reviews, tc clears (lua/lunulatest.lua)
require("lunulatest").attach(0)
-- Layout: <localleader>tf formats the buffer (lua/lunulafmt.lua); vim.g.lunula_fmt_on_save = true formats on write
require("lunulafmt").attach(0)
-- Diagnostics from `lunula check` after each write, and :LunulaCheck (lua/lunulacheck.lua); vim.g.lunula_check = false: only when asked
require("lunulacheck").attach(0)

-- vim-sexp and vim-sexp-mappings-for-regular-people (if installed) make their keys (>), <(, dsf, ...) on FileType, for
-- the filetypes in g:sexp_filetypes, which does not have Lunula unless you add it. Make them for this buffer as for
-- Clojure. The second plugin sets itself up at VimEnter, so a file opened from the command line waits for that.
local sexp_fts = vim.g.sexp_filetypes or ""
if vim.g.lunula_sexp ~= false and not vim.tbl_contains(vim.split(sexp_fts, ","), "lunula") then
  local buf = vim.api.nvim_get_current_buf()
  local function maps()
    if not vim.api.nvim_buf_is_valid(buf) or vim.b[buf].lunula_sexp_done then return end
    vim.b[buf].lunula_sexp_done = true
    vim.api.nvim_buf_call(buf, function()
      for _, group in ipairs({ "sexp_filetypes", "sexp_mappings_for_regular_people" }) do
        if vim.fn.exists("#" .. group .. "#FileType#clojure") == 1 then
          vim.cmd("silent doautocmd <nomodeline> " .. group .. " FileType clojure")
        end
      end
    end)
  end
  if vim.v.vim_did_enter == 1 then maps() else vim.api.nvim_create_autocmd("VimEnter", { once = true, callback = maps }) end
end
