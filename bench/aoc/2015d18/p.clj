;; AoC 2015 day 18: Game of Life on a 100x100 grid, a flat vector of 0/1
(require '[clojure.string :as str])
(def N 100)
(def deltas (for [dr [-1 0 1] dc [-1 0 1] :when (not= [dr dc] [0 0])] [dr dc]))

(defn step [g]
  (let [g ^longs g
        o (long-array (* N N))]
    (dotimes [i (* N N)]
      (let [r (quot i N) c (rem i N)
            n (reduce (fn [acc [dr dc]]
                        (let [rr (+ r (long dr)) cc (+ c (long dc))]
                          (if (and (< -1 rr N) (< -1 cc N))
                            (+ acc (aget g (+ (* rr N) cc)))
                            acc)))
                      0 deltas)]
        (aset o i (if (or (= n 3) (and (= n 2) (= 1 (aget g i)))) 1 0))))
    o))

(def corners [0 (dec N) (* N (dec N)) (dec (* N N))])
(defn stuck [g] (let [g (aclone ^longs g)] (doseq [c corners] (aset g (int c) 1)) g))
(defn total [g] (reduce + 0 (seq ^longs g)))

(let [s (str/join "" (str/split-lines (str/trim (slurp (first *command-line-args*)))))
      g (long-array (map #(if (= % \#) 1 0) s))
      run (fn [g f] (loop [g g k 0] (if (< k 100) (recur (f g) (inc k)) g)))]
  (println "part1" (total (run g step)))
  (println "part2" (total (run (stuck g) #(stuck (step %))))))
