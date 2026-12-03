(defn mk [d] (if (= d 0) [nil nil] [(mk (- d 1)) (mk (- d 1))]))
(defn chk [t] (let [l (nth t 0)] (if (= l nil) 1 (+ 1 (+ (chk l) (chk (nth t 1)))))))
(println (loop [i 0 s 0] (if (< i 40) (recur (+ i 1) (+ s (chk (mk 16)))) s)))
