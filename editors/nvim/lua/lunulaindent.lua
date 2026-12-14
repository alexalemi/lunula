-- Lunula's indent (indent/lunula.vim): the layout of `lunula fmt` (tools/fmt.lun, %fmt-layout's indent), so that
-- Parinfer, which places closing brackets by indentation, keeps them where fmt would.
--
-- With the tree-sitter parser (editors/tree-sitter-lunula, installed by make install) the rules are read off the
-- tree. Without it, or where the tree has an ERROR, it is Neovim's Clojure indent with fmt's rules on top.
--
-- fmt's rules, for the innermost open bracket before the line:
--   in a vector, map or set: one column past the bracket;
--   in a list with nothing after the bracket yet: one column past it;
--   head a body form of the :inner kind (defn, fn, if, any def...): two columns past the paren;
--   head a body form with k special arguments (let 1, cond 0): under the first argument when more than k are on the
--     head's line, else two columns past the paren:  (cond (a) x        (try (f)
--                                                          (b) y)            (catch e 0))
--   any other head that is not a number: under the first argument when that is on the head's line, else one column in;
--   a number first (a list of data): one column in.
local M = {}

-- fmt's %fmt-forms; keep the two in step
local forms = {
  fn = "inner", defn = "inner", defmacro = "inner", defmethod = "inner", defc = "inner", native = "inner",
  def = "inner", ["if"] = "inner", ["if-not"] = "inner", ["if-let"] = "inner",
  let = 1, loop = 1, when = 1, ["when-not"] = 1, ["when-let"] = 1, ["when-some"] = 1, doseq = 1, dotimes = 1, ["for"] = 1, case = 1,
  match = 1, catch = 1, hold = 1, ensure = 1, ["%handle"] = 1, ["%loop"] = 1, ["%defop"] = 1,
  ["do"] = 0, cond = 0, try = 0, escape = 0, yields = 0, ["all-results"] = 0, ["first-result"] = 0, answer = 0,
  run = 0, generate = 0, comment = 0,
}
local function rule(h)
  if not h then return nil end
  if forms[h] ~= nil then return forms[h] end
  if vim.startswith(h, "def") then return "inner" end
  if vim.startswith(h, "with-") then return 0 end
  return nil
end
local function is_number(t) return t:match("^[-+]?%d") ~= nil end

-- the column (in characters, as fmt counts) of byte col c (0-based) on row r (0-based)
local function column(r, c)
  return vim.fn.strchars(vim.api.nvim_buf_get_text(0, r, 0, r, c, {})[1] or "")
end

local brackets = { list = 1, short_fn = 2, vector = 1, map = 1, set = 2 }

-- The indent from the tree, or nil when there is none to be had (no parser, or an ERROR on the way up).
local function from_tree(lnum)
  local ok, parser = pcall(vim.treesitter.get_parser, 0, "lunula", { error = false })
  if not ok or not parser then return nil end
  local tree = parser:parse({ lnum - 2 < 0 and 0 or lnum - 2, lnum })[1]
  if not tree then return nil end
  local row = lnum - 1
  local line = vim.fn.getline(lnum)
  local col = (line:find("%S") or 1) - 1
  local node = tree:root():descendant_for_range(row, col, row, col)
  -- climb to the innermost bracket that opened before this line's start
  while node do
    local t = node:type()
    if t == "ERROR" then return nil end
    local sr, sc = node:start()
    local before = sr < row or (sr == row and sc < col)
    if (t == "string" or t == "raw_string") and sr < row then return -1 end  -- inside a string: as it is
    if brackets[t] and before then break end
    if t == "source" then return 0 end
    node = node:parent()
  end
  if not node then return 0 end
  local t = node:type()
  local br, bc = node:start()
  local open = column(br, bc) + brackets[t] - 1  -- column of the bracket itself ( or { of #{ #(
  if t == "vector" or t == "map" or t == "set" then return open + 1 end
  -- the elements before this line
  local elems = {}
  for child in node:iter_children() do
    if child:named() and child:type() ~= "comment" then
      local cr, cc = child:start()
      if cr < row or (cr == row and cc < col) then table.insert(elems, child) end
    end
  end
  if #elems == 0 then return open + 1 end
  local head = elems[1]
  local hr = head:start()
  local ht = head:type()
  local htext = vim.treesitter.get_node_text(head, 0)
  local name = (ht == "symbol" or ht == "nil" or ht == "boolean") and htext or nil
  local sym = ht == "symbol" or ht == "nil" or ht == "boolean" or ht == "keyword"
  local on_head, arg = 0, nil
  for i = 2, #elems do
    local er, ec = elems[i]:start()
    if er == hr then
      on_head = on_head + 1
      if i == 2 then arg = column(er, ec) end
    end
  end
  local r = rule(name)
  if r == "inner" then return open + 2 end
  if r then return (arg and on_head > r) and arg or open + 2 end
  if sym and arg then return arg end
  return open + 1
end

-- ───── Without the tree: Neovim's Clojure indent, which goes by syntax, and the same rules on top

local function ignored(l, c)
  if not vim.fn.getline(l):find('[";]') then return false end  -- syntax is slow to ask
  local name = vim.fn.synIDattr(vim.fn.synID(l, c, 0), "name"):lower()
  return name:find("string") ~= nil or name:find("comment") ~= nil
end

-- the head of the list that opens at col c (1-based) of line s, and the 0-based columns of the arguments after it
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

local function from_syntax(lnum)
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
  if not head then return base end
  if head:match("^:") or is_number(head) then return c end
  local r = rule(head)
  if r == nil then return #args == 0 and c or args[1] end
  if r ~= "inner" and #args > r then return args[1] end
  return base
end

function M.indent()
  local lnum = vim.v.lnum
  return from_tree(lnum) or from_syntax(lnum)
end

return M
