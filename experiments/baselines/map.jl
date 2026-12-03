function go() m=Dict{Int,Int}(); for i in 0:999999; k=mod(i*7919,10007); m[k]=get(m,k,0)+1; end; length(m) end; println(go())
