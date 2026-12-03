local function sieve(n) local v={} for i=0,n-1 do v[i]=true end local i=2 while i*i<n do if v[i] then for j=i*i,n-1,i do v[j]=false end end i=i+1 end return v end
local v=sieve(2000000) local c=-2 for i=0,1999999 do if v[i] then c=c+1 end end print(c)
