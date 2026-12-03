(var m @{}) (for i 0 1000000 (def k (mod (* i 7919) 10007)) (put m k (+ 1 (get m k 0)))) (print (length m))
