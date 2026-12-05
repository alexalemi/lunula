; AoC 2017 day 5: jumps through an array of offsets, changed in place as it goes.
(require '[clojure.string :as str])

(defn steps [jumps change]
  (let [js (int-array jumps) n (alength js)]
    (loop [pc 0 cnt 0]
      (if (or (< pc 0) (>= pc n)) cnt
        (let [o (aget js pc)]
          (aset js pc (int (change o)))
          (recur (+ pc o) (inc cnt)))))))

(defn main []
  (let [jumps (mapv parse-long (str/split-lines (str/trim (slurp (first *command-line-args*)))))]
    (println "part1" (steps jumps inc))
    (println "part2" (steps jumps #(if (>= % 3) (dec %) (inc %))))))
(main)
