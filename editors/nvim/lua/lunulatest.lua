-- lunulatest.lua: run `lunula --test` on the buffer's (test expr expected) forms, from Neovim.
--
--   <localleader>tj  :LunulaTest           check this file: ✓ / ✗ / ○ beside each test, what it got below a failure
--   <localleader>ta  :LunulaTestAccept     fill in the tests with no expected value, reload, check again
--   <localleader>tA  :LunulaTestAcceptAll  also replace the wrong expected values with what the tests got
--   <localleader>tr  :LunulaTestReview     go through the wrong ones and failing ones: y replaces, n keeps, q stops
--   <localleader>tc  :LunulaTestClear      remove the marks
--
-- The maps are buffer-local, in Lunula buffers (ftplugin/lunula.lua). Change them with
--   require("lunulatest").setup({ map = { check = "<localleader>tj", accept = ..., accept_all = ..., review = ...,
--                                         clear = ... }, cmd = "lunula", on_save = false })
-- or set vim.g.lunula_test_maps = false for none. Errors (a file stopped early) are diagnostics, so ]d reaches them.

local M = {}
local cfg = {
  cmd = "lunula",
  on_save = false,
  map = { check = "<localleader>tj", accept = "<localleader>ta", accept_all = "<localleader>tA",
          review = "<localleader>tr", clear = "<localleader>tc" },
}
local ns = vim.api.nvim_create_namespace("lunulatest")
local dns = vim.api.nvim_create_namespace("lunulatest-errors")

local function notify(msg, level) vim.notify("lunula --test: " .. msg, level) end

local function current_file()
  local file = vim.api.nvim_buf_get_name(0)
  if file == "" then notify("this buffer has no file", vim.log.levels.ERROR) return end
  return vim.fn.fnamemodify(file, ":p")
end

-- In the file's folder, so a relative (*slurp* "input.txt") finds its file.
local function run(file, extra)
  local argv = { cfg.cmd, "--test" }
  if extra then argv[#argv + 1] = extra end
  argv[#argv + 1] = file
  local ok, r = pcall(function()
    return vim.system(argv, { cwd = vim.fs.dirname(file), text = true, timeout = 120000 }):wait()
  end)
  if not ok then return { code = 2, out = "could not run " .. cfg.cmd } end
  return { code = r.code, out = (r.stdout or "") .. (r.stderr or "") }
end

-- What the run said. tests: line -> { want = {lines} | nil, got = "..." }; stopped: the line an error stopped the
-- file at (or true when it has no line), with its message; summary: the last line.
local function parse(out, file)
  local res, cur, mode = { tests = {}, summary = "" }, nil, nil
  local lines = vim.split(out, "\n", { plain = true })
  local pre = file .. ":"
  for i, l in ipairs(lines) do
    local n = l:sub(1, #pre) == pre and l:sub(#pre + 1):match("^(%d+): ")
    if n then
      cur = { want = nil, got = nil }
      res.tests[tonumber(n)] = cur
      mode = nil
    elseif l == file .. ": an error stopped the file; the tests after it did not run" then
      cur, mode = nil, "error"
      res.stopped = { line = true, msg = "" }
    elseif mode == "error" and res.stopped then
      if res.stopped.msg == "" and l:match("^error: ") then res.stopped.msg = l:gsub("^error: ", "") end
      local ln = l:match("^%s+(%d+) | ")
      if ln and res.stopped.line == true then res.stopped.line = tonumber(ln) end
      if l:match(" printed:$") or l:match("^%d+ files?, ") then mode = nil end
    elseif cur and l:sub(1, 7) == "  want " then
      cur.want, mode = { l:sub(8) }, "want"
    elseif cur and l:sub(1, 7) == "  got  " then
      cur.got, mode = l:sub(8), nil
    elseif cur and l:match("^  no expected value; got ") then
      cur.got = l:gsub("^  no expected value; got ", ""):gsub(" %(it does not read back.*$", "")
      cur.unreadable = l:match("does not read back") ~= nil
      mode = nil
    elseif cur and mode == "want" then
      table.insert(cur.want, l)
    end
  end
  for i = #lines, 1, -1 do if lines[i] ~= "" then res.summary = lines[i] break end end
  return res
end

local function is_test(l) return l:match("^%s*%(test[%s)]") ~= nil end

local function mark(buf, res)
  vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
  local stop = res.stopped and res.stopped.line
  for i, l in ipairs(vim.api.nvim_buf_get_lines(buf, 0, -1, false)) do
    if is_test(l) then
      local t = res.tests[i]
      local text, hl, below = " ✓", "DiagnosticOk", nil
      if t and t.want then
        text, hl = " ✗", "DiagnosticError"
        below = { { { "  got  " .. (t.got or "?"), hl } } }
      elseif t then
        text, hl = " ○ not recorded", "DiagnosticWarn"
        below = { { { "  → " .. (t.got or "?") .. (t.unreadable and "  (does not read back: --accept leaves it)" or ""), hl } } }
      elseif stop and (stop == true or i >= stop) then
        text, hl = i == stop and " ✗ stopped here" or " · did not run", i == stop and "DiagnosticError" or "Comment"
      end
      vim.api.nvim_buf_set_extmark(buf, ns, i - 1, 0, { virt_text = { { text, hl } }, virt_lines = below })
    end
  end
  local ds = {}
  if res.stopped then
    local ln = res.stopped.line == true and 1 or res.stopped.line
    ds[1] = { lnum = ln - 1, col = 0, message = res.stopped.msg ~= "" and res.stopped.msg or "an error stopped the file",
              source = "lunula --test", severity = vim.diagnostic.severity.ERROR }
  end
  vim.diagnostic.set(dns, buf, ds, { virtual_text = true, signs = true })
end

local function report(r, res)
  local s = res.summary:gsub(" %(%-%-accept.*%)$", "")
  if r.code == 2 and not res.stopped then
    notify(vim.trim(r.out), vim.log.levels.ERROR)
  else
    notify(s, r.code == 0 and vim.log.levels.INFO or vim.log.levels.WARN)
  end
end

local function check_buf(buf, file)
  local r = run(file)
  local res = parse(r.out, file)
  mark(buf, res)
  report(r, res)
  return res
end

local function save() vim.cmd("silent noautocmd update") end -- lunula reads the file on disk

local function reload()
  local view = vim.fn.winsaveview()
  vim.cmd("silent edit")
  vim.fn.winrestview(view)
end

function M.check()
  local file = current_file() if not file then return end
  save()
  return check_buf(vim.api.nvim_get_current_buf(), file)
end

local function accept(flag)
  local file = current_file() if not file then return end
  save()
  run(file, flag)
  reload()
  check_buf(vim.api.nvim_get_current_buf(), file)
end
function M.accept() accept("--accept") end
function M.accept_all() accept("--accept-all") end

-- Where the form starting at the text's first ( ends: the index of its closing paren (strings and comments skipped).
local function form_end(text)
  local depth, i, instr = 0, text:find("(", 1, true), false
  while i and i <= #text do
    local ch = text:sub(i, i)
    if instr then
      if ch == "\\" then i = i + 1 elseif ch == '"' then instr = false end
    elseif ch == '"' then instr = true
    elseif ch == ";" then i = text:find("\n", i, true) or #text
    elseif ch == "(" or ch == "[" or ch == "{" then depth = depth + 1
    elseif ch == ")" or ch == "]" or ch == "}" then depth = depth - 1 if depth == 0 then return i end end
    i = i + 1
  end
end

-- Each test that got something else: show want and got, y writes got in place of want, n keeps it, q stops.
-- A test with no expected value is filled in with y too. The buffer is changed (and saved at the end).
function M.review()
  local file = current_file() if not file then return end
  save()
  local buf = vim.api.nvim_get_current_buf()
  local res = check_buf(buf, file)
  local todo = {}
  for n, t in pairs(res.tests) do if t.got and not t.unreadable then todo[#todo + 1] = n end end
  table.sort(todo, function(a, b) return a > b end) -- from the bottom up, so earlier line numbers stay right
  local changed = 0
  for _, n in ipairs(todo) do
    local t = res.tests[n]
    vim.api.nvim_win_set_cursor(0, { n, 0 })
    vim.cmd("normal! zz")
    vim.cmd("redraw")
    local q = t.want and ("want " .. table.concat(t.want, "\n     ") .. "\ngot  " .. t.got .. "\nreplace? [y/n/q] ")
                      or ("no expected value; got " .. t.got .. "\nfill in? [y/n/q] ")
    vim.api.nvim_echo({ { q } }, false, {})
    local ok, c = pcall(vim.fn.getcharstr)
    if not ok or c == "q" or c == "\27" then break end
    if c == "y" then
      local lines = vim.api.nvim_buf_get_lines(buf, n - 1, -1, false)
      local text = table.concat(lines, "\n")
      local close = form_end(text)
      local s, e
      if close and t.want then
        -- the expected value is the form's last item: the last place its text is found before the closing paren
        local w, from = table.concat(t.want, "\n"), 1
        while true do
          local a, b = text:find(w, from, true)
          if not a or b >= close then break end
          s, e, from = a, b, a + 1
        end
      elseif close then
        s, e = close, close - 1 -- (test expr): before the closing paren
      end
      if s then
        local new = text:sub(1, s - 1) .. (t.want and "" or " ") .. t.got .. text:sub(e + 1)
        vim.api.nvim_buf_set_lines(buf, n - 1, -1, false, vim.split(new, "\n", { plain = true }))
        changed = changed + 1
      else
        notify("line " .. n .. ": could not find the expected value in the buffer; left it", vim.log.levels.WARN)
      end
    end
  end
  vim.api.nvim_echo({ { "" } }, false, {})
  if changed > 0 then save() end
  check_buf(buf, file)
end

function M.clear()
  local buf = vim.api.nvim_get_current_buf()
  vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
  vim.diagnostic.reset(dns, buf)
end

-- The buffer-local maps and the save hook, for one Lunula buffer.
function M.attach(buf)
  if vim.g.lunula_test_maps == false then return end
  local function map(key, fn, desc)
    if key then vim.keymap.set("n", key, fn, { buffer = buf, silent = true, desc = desc }) end
  end
  map(cfg.map.check, M.check, "Lunula: check this file's tests")
  map(cfg.map.accept, M.accept, "Lunula: fill in missing expected values")
  map(cfg.map.accept_all, M.accept_all, "Lunula: write what every test got")
  map(cfg.map.review, M.review, "Lunula: review the changed tests one by one")
  map(cfg.map.clear, M.clear, "Lunula: clear the test marks")
  if cfg.on_save then
    vim.api.nvim_create_autocmd("BufWritePost", { buffer = buf, callback = function()
      local file = vim.fn.fnamemodify(vim.api.nvim_buf_get_name(buf), ":p")
      check_buf(buf, file)
    end })
  end
end

function M.setup(opts)
  opts = opts or {}
  cfg = vim.tbl_deep_extend("force", cfg, opts)
  for _, b in ipairs(vim.api.nvim_list_bufs()) do
    if vim.api.nvim_buf_is_loaded(b) and vim.bo[b].filetype == "lunula" then M.attach(b) end
  end
end

return M
