-- Lunula in Neovim: if Conjure is installed, evaluate .lun buffers through Conjure's nREPL client, talking to
-- `lunula --nrepl`. Conjure finds the server through .nrepl-port, or starts one itself (see ftplugin/lunula.vim).
local function register()
  local ok, cfg = pcall(require, "conjure.config")
  if not ok then return end
  local fts = vim.g["conjure#filetypes"] or cfg.filetypes() or {}
  if not vim.tbl_contains(fts, "lunula") then
    fts = vim.list_extend(vim.deepcopy(fts), { "lunula" })
    vim.g["conjure#filetypes"] = fts
  end
  vim.g["conjure#filetype#lunula"] = vim.g["conjure#filetype#lunula"] or "conjure.client.clojure.nrepl"
end
register()
-- Conjure may load after this file (lazy loading): try again once everything is up
vim.api.nvim_create_autocmd("VimEnter", { once = true, callback = register })

-- Tests (lua/lunulatest.lua): :LunulaTest marks each (test ...) form ✓ / ✗ / ○ and shows what a failing one got;
-- :LunulaTestAccept fills in missing expected values; :LunulaTestAcceptAll also replaces wrong ones; :LunulaTestReview
-- goes through them one by one. In Lunula buffers they are <localleader>tj, ta, tA, tr (and tc clears the marks).
local function t(f) return function() require("lunulatest")[f]() end end
vim.api.nvim_create_user_command("LunulaTest", t("check"), { desc = "Check this file's tests" })
vim.api.nvim_create_user_command("LunulaTestAccept", t("accept"), { desc = "Fill in missing expected values" })
vim.api.nvim_create_user_command("LunulaTestAcceptAll", t("accept_all"), { desc = "Write what every test got, replacing wrong values too" })
vim.api.nvim_create_user_command("LunulaTestReview", t("review"), { desc = "Go through the changed tests one by one" })
vim.api.nvim_create_user_command("LunulaTestClear", t("clear"), { desc = "Remove the test marks" })

-- Layout (lua/lunulafmt.lua): :LunulaFmt formats the buffer with `lunula --fmt`; <localleader>tf in Lunula buffers.
vim.api.nvim_create_user_command("LunulaFmt", function() require("lunulafmt").format(0) end, { desc = "Format this Lunula buffer" })
