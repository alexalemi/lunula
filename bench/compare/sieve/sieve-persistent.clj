;; persistent vector, same shape as sieve.lun
(defn sieve [^long n]
  (loop [i 2 v (vec (repeat n true))]
    (if (< (* i i) n)
      (recur (inc i) (if (nth v i) (loop [j (* i i) v v] (if (< j n) (recur (+ j i) (assoc v j false)) v)) v))
      v)))
(defn run [] (reduce (fn [^long a x] (if x (inc a) a)) -2 (sieve 10000000)))
(when-not (System/getenv "NOMAIN") (println (run)))
