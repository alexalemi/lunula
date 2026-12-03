(defn fill [n] (vec (repeat n true)))
(defn mark [v i n] (loop [j (* i i) v v] (if (< j n) (recur (+ j i) (assoc v j false)) v)))
(defn sieve [n] (loop [i 2 v (fill n)] (if (< (* i i) n) (recur (+ i 1) (if (nth v i) (mark v i n) v)) v)))
(println (reduce (fn [a x] (if x (+ a 1) a)) -2 (sieve 2000000)))
