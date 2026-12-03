(defn run []
  (loop [i 0 x 1 s 0]
    (if (< i 30000000)
      (let [y (rem (+ (* x 75) 74) 65537)] (recur (inc i) y (+ s y)))
      s)))
(when-not (System/getenv "NOMAIN") (println (run)))
