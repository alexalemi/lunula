;; AoC 2020 day 15: the memory game; seen[x] is the turn x was last spoken (0 = never), 30M turns.
(require '[clojure.string :as str])

(defn play [start n]
  (let [n (long n)
        k (count start)
        seen (int-array n)]
    (dotimes [i (dec k)] (aset seen (int (nth start i)) (int (inc i))))
    (loop [t (long k) x (long (last start))]
      (if (= t n) x
        (let [prev (long (aget seen x))]
          (aset seen x (int t))
          (recur (inc t) (if (= prev 0) 0 (- t prev))))))))

(defn -main [path]
  (let [start (mapv #(parse-long (str/trim %)) (str/split (str/trim (slurp path)) #","))]
    (println "part1" (play start 2020))
    (println "part2" (play start 30000000))))

(-main (first *command-line-args*))
