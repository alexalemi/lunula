; AoC 2022 day 20: mixing a circular list. ring holds original indices in current order; each move finds the index, cuts it out and puts it back.
(require '[clojure.string :as str])

(defn index-of [^ints v x]
  (loop [i 0] (if (= (aget v i) x) i (recur (inc i)))))

(defn mix! [^longs nums ^ints ring]
  (let [n (alength nums)]
    (dotimes [i n]
      (let [p (long (index-of ring i))
            q (long (mod (+ p (aget nums i)) (dec n)))]
        (cond
          (> q p) (System/arraycopy ring (inc p) ring p (- q p))
          (< q p) (System/arraycopy ring q ring (inc q) (- p q)))
        (aset ring q (int i))))
    ring))

(defn coords [^longs nums ^ints ring]
  (let [n (alength nums)
        z (loop [z 0] (if (zero? (aget nums (aget ring z))) z (recur (inc z))))]
    (reduce + (map #(aget nums (aget ring (mod (+ z %) n))) [1000 2000 3000]))))

(let [path (first *command-line-args*)
      nums (long-array (map #(Long/parseLong %) (remove str/blank? (str/split-lines (slurp path)))))
      n (alength nums)
      big (long-array (map #(* % 811589153) nums))
      fresh #(int-array (range n))]
  (println "part1" (coords nums (mix! nums (fresh))))
  (println "part2" (coords big (let [r (fresh)] (dotimes [_ 10] (mix! big r)) r))))
