local function run(n) local x, s = 1, 0 for _ = 1, n do x = (x * 75 + 74) % 65537; s = s + x end return s end
print(string.format("%d", run(30000000)))
