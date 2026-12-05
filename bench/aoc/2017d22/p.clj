; AoC 2017 day 22: a virus walking an infinite grid. The grid is a map of [x y] to state.
(require '[clojure.string :as str])
(def turns {:clean 3 :weakened 0 :infected 1 :flagged 2})     ; how many right turns
(def dirs [[0 -1] [1 0] [0 1] [-1 0]])                         ; up right down left

(defn bursts [grid n next-state]
  (loop [grid (transient grid) x 0 y 0 d 0 i 0 infections 0]
    (if (= i n) infections
      (let [s (get grid [x y] :clean)
            d (long (mod (+ d (long (turns s))) 4))
            s2 (next-state s)
            [dx dy] (dirs d)]
        (recur (assoc! grid [x y] s2) (+ x (long dx)) (+ y (long dy)) d (inc i) (if (= s2 :infected) (inc infections) infections))))))

(defn main []
  (let [rows (vec (str/split-lines (str/trim (slurp (first *command-line-args*)))))
        h (quot (count rows) 2)
        grid (into {} (for [y (range (count rows)) x (range (count (rows y))) :when (= \# (get (rows y) x))]
                        [[(- x h) (- y h)] :infected]))]
    (println "part1" (bursts grid 10000 {:clean :infected :infected :clean}))
    (println "part2" (bursts grid 10000000 {:clean :weakened :weakened :infected :infected :flagged :flagged :clean}))))
(main)
