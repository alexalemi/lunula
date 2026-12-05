-- lunulafmt.lua: lay out a Lunula buffer with `lunula --fmt` (indentation and spacing only; see tools/fmt.lun).
--
--   :LunulaFmt            format the buffer (the cursor stays where it was); also <localleader>tf in Lunula buffers
--   vim.g.lunula_fmt_on_save = true    format before each write
--
-- An error (the buffer does not read) leaves the buffer as it is and shows the message.

local M = {}

function M.format(buf)
  buf = (buf == nil or buf == 0) and vim.api.nvim_get_current_buf() or buf
  local lines = vim.api.nvim_buf_get_lines(buf, 0, -1, false)
  local src = table.concat(lines, "\n") .. "\n"
  local ok, r = pcall(function() return vim.system({ "lunula", "--fmt" }, { stdin = src, text = true, timeout = 20000 }):wait() end)
  if not ok then vim.notify("lunula --fmt: could not run lunula", vim.log.levels.ERROR) return end
  if r.code ~= 0 then
    vim.notify(vim.trim(r.stderr or "lunula --fmt failed"), vim.log.levels.ERROR)
    return
  end
  local out = r.stdout or ""
  if out == src then return end
  local new = vim.split(out:gsub("\n$", ""), "\n", { plain = true })
  local views = {}
  for _, w in ipairs(vim.fn.win_findbuf(buf)) do views[w] = vim.api.nvim_win_call(w, vim.fn.winsaveview) end
  vim.api.nvim_buf_set_lines(buf, 0, -1, false, new)
  for w, v in pairs(views) do vim.api.nvim_win_call(w, function() vim.fn.winrestview(v) end) end
end

function M.attach(buf)
  if vim.g.lunula_test_maps ~= false then
    vim.keymap.set("n", "<localleader>tf", function() M.format(buf) end, { buffer = buf, silent = true, desc = "Lunula: format the buffer" })
  end
  if vim.g.lunula_fmt_on_save then
    vim.api.nvim_create_autocmd("BufWritePre", { buffer = buf, callback = function() M.format(buf) end })
  end
end

return M
