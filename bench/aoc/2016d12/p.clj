;; AoC 2016 day 12: assembunny. Registers in a vector [a b c d]; an operand is a register index or a number.
(require '[clojure.string :as str])
(def regs {"a" 0 "b" 1 "c" 2 "d" 3})
(defn operand [s] (if-let [r (regs s)] [:reg r] [:num (parse-long s)]))
(defn parse [l] (let [[op & args] (str/split l #" ")] (into [(keyword op)] (map operand args))))

(defn run-prog [prog r]
  (let [n (count prog)]
    (loop [pc 0 r r]
      (if (>= pc n) r
        (let [val (fn [[k x]] (if (= k :reg) (r x) x))]
          (let [[op x y] (prog pc)]
            (case op
              :cpy (recur (inc pc) (assoc r (second y) (val x)))
              :inc (recur (inc pc) (update r (second x) inc))
              :dec (recur (inc pc) (update r (second x) dec))
              :jnz (recur (if (= 0 (val x)) (inc pc) (+ pc (val y))) r))))))))

(let [prog (mapv parse (str/split-lines (str/trim (slurp (first *command-line-args*)))))]
  (println "part1" ((run-prog prog [0 0 0 0]) 0))
  (println "part2" ((run-prog prog [0 0 1 0]) 0)))
