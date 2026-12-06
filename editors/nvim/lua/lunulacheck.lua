-- lunulacheck.lua: `lunula check` (undefined names, wrong numbers of arguments) as diagnostics.
--
--   :LunulaCheck                     check the buffer's file as saved
--   vim.g.lunula_check = false       do not also check after each write
--
-- Checking expands macros and runs imports, so it happens when you save, never when a file is only opened.

local M = {}
local ns = vim.api.nvim_create_namespace("lunulacheck")

-- check's output ("file:line: message" lines) as diagnostics
function M.parse(out)
  local ds = {}
  for line in out:gmatch("[^\n]+") do
    local n, msg = line:match("^.-:(%d+): (.*)$")
    if n then
      ds[#ds + 1] = { lnum = math.max(tonumber(n) - 1, 0), col = 0, message = msg, source = "lunula", severity = vim.diagnostic.severity.WARN }
    end
  end
  return ds
end

function M.check(buf)
  local file = vim.api.nvim_buf_get_name(buf)
  if file == "" then return end
  pcall(vim.system, { "lunula", "check", file }, { text = true, timeout = 20000 }, vim.schedule_wrap(function(r)
    if vim.api.nvim_buf_is_valid(buf) then vim.diagnostic.set(ns, buf, M.parse((r.stdout or "") .. "\n" .. (r.stderr or ""))) end
  end))
end

function M.attach(buf)
  buf = (buf == nil or buf == 0) and vim.api.nvim_get_current_buf() or buf
  vim.api.nvim_buf_create_user_command(buf, "LunulaCheck", function() M.check(buf) end, { desc = "Lunula: check the file" })
  vim.api.nvim_create_autocmd("BufWritePost", { buffer = buf, group = vim.api.nvim_create_augroup("lunulacheck" .. buf, {}),
    callback = function() if vim.g.lunula_check ~= false then M.check(buf) end end })
end

return M
