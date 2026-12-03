(defn mk [d] (if (= d 0) [nil nil] [(mk (- d 1)) (mk (- d 1))]))
(defn chk [t] (if (nil? (t 0)) 1 (+ 1 (chk (t 0)) (chk (t 1)))))
(var s 0) (for i 0 40 (+= s (chk (mk 16)))) (print s)
