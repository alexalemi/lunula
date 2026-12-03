# tuples, which are immutable
(defn mk [d] (if (= d 0) [nil nil] [(mk (- d 1)) (mk (- d 1))]))
(defn chk [[l r]] (if (nil? l) 1 (+ 1 (chk l) (chk r))))
(var s 0)
(repeat 40 (+= s (chk (mk 16))))
(print s)
