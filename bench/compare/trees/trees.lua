local function mk(d) if d == 0 then return {false, false} end return {mk(d - 1), mk(d - 1)} end
local function chk(t) local l = t[1] if not l then return 1 end return 1 + chk(l) + chk(t[2]) end
local s = 0 for _ = 1, 40 do s = s + chk(mk(16)) end print(s)
