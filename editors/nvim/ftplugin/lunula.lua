-- Conjure (if installed) talks to `lunula --nrepl`: with no .nrepl-port here, it starts one itself.
-- The Clojure client's printing and namespace helpers don't apply to Lunula, so they are off for these buffers.
local b = vim.b
b["conjure#client#clojure#nrepl#connection#auto_repl#cmd"] = "lunula --nrepl $port"
b["conjure#client#clojure#nrepl#connection#auto_repl#hidden"] = true
b["conjure#client#clojure#nrepl#eval#pretty_print"] = false
b["conjure#client#clojure#nrepl#eval#auto_require"] = false
