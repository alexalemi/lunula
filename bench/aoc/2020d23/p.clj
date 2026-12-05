; AoC 2020 day 23: crab cups. Successor array (next[c] = cup after c); 10M moves over 1M cups.
(require '[clojure.string :as str])

(defn play [cups total moves]
  (let [n (count cups)
        all (into (vec cups) (range (inc n) (inc total)))
        ^ints succ (int-array (inc total))]
    (dotimes [i total]
      (aset succ (all i) (int (all (mod (inc i) total)))))
    (loop [cur (long (first cups)) k (long moves)]
      (if (zero? k)
        succ
        (let [a (long (aget succ cur)) b (long (aget succ a)) c (long (aget succ b))
              dest (loop [d (dec cur)]
                     (let [d (if (zero? d) total d)]
                       (if (or (= d a) (= d b) (= d c)) (recur (dec d)) d)))
              after-c (long (aget succ c)) after-dest (aget succ dest)]
          (aset succ cur (int after-c))
          (aset succ c after-dest)
          (aset succ dest (int a))
          (recur after-c (dec k)))))))

(let [path (first *command-line-args*)
      cups (mapv #(- (int %) 48) (str/trim (slurp path)))
      ^ints s1 (play cups 9 100)
      ^ints s2 (play cups 1000000 10000000)]
  (println "part1" (apply str (loop [c (aget s1 1) acc []] (if (= c 1) acc (recur (aget s1 c) (conj acc c))))))
  (println "part2" (* (long (aget s2 1)) (long (aget s2 (aget s2 1))))))
