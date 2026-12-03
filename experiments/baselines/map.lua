local m={} local n=0 for i=0,999999 do local k=(i*7919)%10007 local v=m[k] if not v then n=n+1 end m[k]=(v or 0)+1 end print(n)
