; AoC 2023 day 17: Clumsy Crucible. Dijkstra with a bucket queue (a map from distance to a vector of states); a state is a cell and the axis it was entered along; each move turns and goes lo..hi steps.
(require '[clojure.string :as str])

(defn least-heat [grid lo hi]
  (let [h (count grid) w (count (first grid))
        ^booleans done (boolean-array (* h w 2))
        expand (fn [buckets d r c axis]
                 (reduce
                  (fn [b sign]
                    (let [dr (if (= axis 0) 0 sign) dc (if (= axis 0) sign 0)]
                      (loop [k 1 cost 0 b b]
                        (let [r2 (+ r (* k dr)) c2 (+ c (* k dc))]
                          (if (or (> k hi) (< r2 0) (>= r2 h) (< c2 0) (>= c2 w))
                            b
                            (let [cost (+ cost (long ((grid r2) c2)))]
                              (recur (inc k) cost
                                     (if (>= k lo)
                                       (update b (+ d cost) (fnil conj []) (+ (* (+ (* r2 w) c2) 2) (- 1 axis)))
                                       b))))))))
                  buckets [1 -1]))]
    (loop [d 0 buckets {0 [0 1]}]
      (let [bucket (get buckets d [])]
        (if (empty? bucket)
          (recur (inc d) (dissoc buckets d))
          (let [s (long (peek bucket))
                buckets (assoc buckets d (pop bucket))
                axis (bit-and s 1) cell (bit-shift-right s 1)
                r (quot cell w) c (rem cell w)]
            (cond
              (and (= r (dec h)) (= c (dec w))) d
              (aget done s) (recur d buckets)
              :else (do (aset done s true)
                        (recur d (expand buckets d r c axis))))))))))

(let [path (first *command-line-args*)
      grid (mapv (fn [l] (mapv #(- (int %) 48) l)) (remove str/blank? (str/split-lines (slurp path))))]
  (println "part1" (least-heat grid 1 3))
  (println "part2" (least-heat grid 4 10)))
