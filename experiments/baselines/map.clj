(loop [i 0 m {}] (if (< i 1000000) (recur (+ i 1) (update m (mod (* i 7919) 10007) (fnil inc 0))) (println (count m))))
