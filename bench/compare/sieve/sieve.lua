local function sieve(n) local v = {} for i = 0, n - 1 do v[i] = true end local i = 2
  while i * i < n do if v[i] then for j = i * i, n - 1, i do v[j] = false end end i = i + 1 end return v end
local v, s = sieve(10000000), 0 for i = 0, 10000000 - 1 do if v[i] then s = s + 1 end end print(s - 2)
