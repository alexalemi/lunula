;; AoC 2018 day 18: lumber collection automaton. Part 2 finds the cycle in the sequence of grids.
(require '[clojure.string :as str])

(defn step [w h g]
  (mapv (fn [i]
          (let [x (rem i w) y (quot i w)
                ns (for [dy [-1 0 1] dx [-1 0 1]
                         :let [a (+ x dx) b (+ y dy)]
                         :when (and (not (and (= dx 0) (= dy 0))) (< -1 a w) (< -1 b h))]
                     (g (+ (* b w) a)))
                n (fn [c] (count (filter #(= % c) ns)))]
            (case (g i)
              \. (if (>= (n \|) 3) \| \.)
              \| (if (>= (n \#) 3) \# \|)
              \# (if (and (>= (n \#) 1) (>= (n \|) 1)) \# \.))))
        (range (* w h))))

(defn value [g] (let [f (frequencies g)] (* (get f \| 0) (get f \# 0))))

(defn -main [path]
  (let [rows (str/split-lines (str/trim (slurp path)))
        w (count (first rows)) h (count rows)
        g0 (vec (mapcat vec rows))
        target 1000000000
        ;; seen: grid -> minute; stops at the first repeat
        [gs start] (loop [gs [] seen {} g g0]
                     (if (contains? seen g) [gs (seen g)]
                       (recur (conj gs g) (assoc seen g (count gs)) (step w h g))))
        period (- (count gs) start)]
    (println "part1" (value (gs 10)))
    (println "part2" (value (gs (+ start (rem (- target start) period)))))))

(-main (first *command-line-args*))
