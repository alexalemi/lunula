-- Lunula's indent (indent/lunula.vim): Neovim's Clojure indent, with the one rule of `lunula fmt` (tools/fmt.lun) it
-- lacks. A form like let or cond takes so many special arguments before its body (let 1, cond 0); when more than that
-- many arguments are on its head's line, the lines after them go under the first argument, not two columns in:
--   (cond (a) x        (try (f)
--         (b) y)            (catch e 0))
-- And any other call goes under its first argument when that is on the head's line, else one column in, not two
-- (Clojure's indent takes m/define for a def; fmt does not); a list of data (a number or keyword first) goes under it:
--   (h/html
--    [:p "x"])
-- The tables are fmt's %fmt-forms; keep them in step. The :inner ones are in 'lispwords' too.
local M = {}

local special = {
  let = 1, when = 1, ["when-not"] = 1, ["when-let"] = 1, ["when-some"] = 1, doseq = 1, ["for"] = 1, case = 1,
  match = 1, catch = 1, hold = 1, ensure = 1, ["%handle"] = 1, ["%loop"] = 1, ["%defop"] = 1,
  ["do"] = 0, cond = 0, try = 0, escape = 0, yields = 0, ["all-results"] = 0, ["first-result"] = 0, answer = 0,
  run = 0, generate = 0, comment = 0,
}

local inner = { fn = true, defn = true, defmacro = true, defmethod = true, defc = true, native = true, def = true,
  ["if"] = true, ["if-not"] = true, ["if-let"] = true }
local function body_form(h)
  return special[h] ~= nil or inner[h] or vim.startswith(h, "def") or vim.startswith(h, "with-")
end

-- in a string or a comment (asked of the syntax only on a line with a quote or a semicolon: it is slow)
local function ignored(l, c)
  if not vim.fn.getline(l):find('[";]') then return false end
  local name = vim.fn.synIDattr(vim.fn.synID(l, c, 0), "name"):lower()
  return name:find("string") ~= nil or name:find("comment") ~= nil
end

-- the head of the list that opens at col c (1-based) of line s, and the 0-based columns of the arguments after it
-- on that line
local function head_line(s, c)
  local head = s:match("^[^%s%(%)%[%]{}\"]+", c + 1)
  if not head then return nil end
  local i, n, depth, args = c + 1 + #head, #s, 0, {}
  while i <= n do
    local ch = s:sub(i, i)
    if ch == ";" then break
    elseif ch == '"' then
      if depth == 0 then table.insert(args, i - 1) end
      i = i + 1
      while i <= n and s:sub(i, i) ~= '"' do if s:sub(i, i) == "\\" then i = i + 1 end i = i + 1 end
    elseif ch:match("[%(%[{]") then
      if depth == 0 then
        local p = i; while p > c + 1 and s:sub(p - 1, p - 1):match("[#'`~@]") do p = p - 1 end
        if not (args[#args] and args[#args] == p - 1) then table.insert(args, p - 1) end
      end
      depth = depth + 1
    elseif ch:match("[%)%]}]") then
      depth = depth - 1
      if depth < 0 then break end
    elseif not ch:match("[%s,]") and depth == 0 and (i == 1 or s:sub(i - 1, i - 1):match("[%s,]")) then
      table.insert(args, i - 1)
    end
    i = i + 1
  end
  return head, args
end

function M.indent()
  local lnum = vim.v.lnum
  local base = vim.fn.GetClojureIndent()
  vim.fn.cursor(lnum, 1)
  local pos = vim.fn.searchpairpos([[\V(\|[\|{]], "", [[\V)\|]\|}]], "bW", function()
    return ignored(vim.fn.line("."), vim.fn.col("."))
  end)
  local l, c = pos[1], pos[2]
  if l <= 0 then return base end
  local s = vim.fn.getline(l)
  if s:sub(c, c) ~= "(" then return base end
  local head, args = head_line(s, c)
  local k = head and special[head]
  if k and #args > k then return args[1] end
  if head and (head:match("^:") or head:match("^[-+]?%d")) then return c end  -- data: under the first item
  if head and not body_form(head) then return #args == 0 and c or args[1] end  -- a call (m/define too, as fmt has it)
  return base
end

return M
