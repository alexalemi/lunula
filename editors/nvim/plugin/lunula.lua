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

-- Snapshot tests: :LunulaJudge runs the buffer's (test ...) forms and shows what would change in a diff;
-- :LunulaJudgeAccept writes the new expected values into the file.
local function judge(accept)
  vim.cmd("silent update")
  local file = vim.fn.expand("%:p")
  local args = { "lunula", "--judge", file }
  if accept then table.insert(args, "--accept") end
  local res = vim.system(args, { text = true }):wait()
  local lines = vim.split(res.stderr or "", "\n", { trimempty = true })
  vim.notify(table.concat(lines, "\n"), res.code == 2 and vim.log.levels.ERROR or vim.log.levels.INFO)
  if accept then vim.cmd("edit!") return end
  if res.code == 1 and vim.fn.filereadable(file .. ".tested") == 1 then
    vim.cmd("diffthis | vertical diffsplit " .. vim.fn.fnameescape(file .. ".tested"))
  end
end
vim.api.nvim_create_user_command("LunulaJudge", function() judge(false) end, { desc = "Run this file's tests and diff the expected values" })
vim.api.nvim_create_user_command("LunulaJudgeAccept", function() judge(true) end, { desc = "Run this file's tests and write in the new expected values" })
