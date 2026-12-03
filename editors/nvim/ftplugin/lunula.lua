-- Conjure (if installed) talks to `lunula --nrepl`: with no .nrepl-port here, it starts one itself.
-- The Clojure client's printing and namespace helpers don't apply to Lunula, so they are off for these buffers.
local b = vim.b
b["conjure#client#clojure#nrepl#connection#auto_repl#cmd"] = "lunula --nrepl $port"
b["conjure#client#clojure#nrepl#connection#auto_repl#hidden"] = true
b["conjure#client#clojure#nrepl#eval#pretty_print"] = false
b["conjure#client#clojure#nrepl#eval#auto_require"] = false

-- Conjure sets up its buffer commands and keys on FileType, for the filetypes it knew when it loaded. Lunula may be added
-- after that (plugin/lunula.lua), so set this buffer up now if Conjure has not.
local ok, mapping = pcall(require, "conjure.mapping")
if ok and vim.fn.exists(":ConjureEvalBuf") ~= 2 then
  pcall(require, "conjure.main")
  if vim.fn.exists(":ConjureEvalBuf") ~= 2 then mapping["on-filetype"]() end
end
