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

-- Tests: :LunulaTest runs the buffer's (test ...) forms (lunula --test FILE) and puts each failure in the quickfix list;
-- :LunulaTestAccept fills in tests with no expected value; :LunulaTestAcceptAll also replaces wrong ones.
local function test(accept)
  vim.cmd("silent update")
  local file = vim.fn.expand("%:p")
  local args = { "lunula", "--test", file }
  if accept then table.insert(args, accept) end
  local res = vim.system(args, { text = true }):wait()
  local lines = vim.split(res.stderr or "", "\n", { trimempty = true })
  if accept then vim.cmd("edit!") end
  vim.fn.setqflist({}, " ", { title = "lunula --test", lines = lines, efm = "%f:%l: %m,%C  %m" })
  vim.notify(lines[#lines] or "", res.code == 0 and vim.log.levels.INFO or vim.log.levels.WARN)
  if res.code ~= 0 and not accept then vim.cmd("copen") end
end
vim.api.nvim_create_user_command("LunulaTest", function() test(false) end, { desc = "Run this file's tests; failures in the quickfix list" })
vim.api.nvim_create_user_command("LunulaTestAccept", function() test("--accept") end, { desc = "Run this file's tests and fill in missing expected values" })
vim.api.nvim_create_user_command("LunulaTestAcceptAll", function() test("--accept-all") end, { desc = "Run this file's tests and write what they got, replacing wrong values too" })
