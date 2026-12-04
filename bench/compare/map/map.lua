local function go(n) local m, c = {}, 0 for i = 0, n - 1 do local k = (i * 7919) % 100003 local v = m[k] if v == nil then c = c + 1 m[k] = 1 else m[k] = v + 1 end end return m, c end
local m, c = go(5000000) print(c .. " " .. m[0] .. " " .. m[99999])
