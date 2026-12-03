(defn mk [^long d] (if (zero? d) [nil nil] [(mk (dec d)) (mk (dec d))]))
(defn chk ^long [t] (let [[l r] t] (if (nil? l) 1 (+ 1 (chk l) (chk r)))))
(defn run [] (loop [i 0 s 0] (if (< i 40) (recur (inc i) (+ s (chk (mk 16)))) s)))
(when-not (System/getenv "NOMAIN") (println (run)))
