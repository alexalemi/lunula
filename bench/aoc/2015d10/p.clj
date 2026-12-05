;; AoC 2015 day 10: look-and-say, 40 and 50 rounds, on a vector of digits
(require '[clojure.string :as str])

(defn say [^longs ds]
  (let [n (alength ds)
        o (long-array (+ (* 2 n) 2))]
    (loop [i 0 m 0]
      (if (< i n)
        (let [d (aget ds i)
              j (loop [j i] (if (and (< j n) (== (aget ds j) d)) (recur (inc j)) j))]
          (aset o m (long (- j i)))
          (aset o (inc m) d)
          (recur j (+ m 2)))
        (java.util.Arrays/copyOf o (int m))))))

(let [s (slurp (first *command-line-args*))
      start (long-array (map #(- (long %) 48) (filter #(Character/isDigit (char %)) s)))
      rounds (fn [ds n] (loop [ds ds k 0] (if (< k n) (recur (say ds) (inc k)) ds)))
      d40 (rounds start 40)]
  (println "part1" (alength ^longs d40))
  (println "part2" (alength ^longs (rounds d40 10))))
