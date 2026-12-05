;; AoC 2019 day 16: Flawed Frequency Transmission; part 1 by prefix sums per phase, part 2 by in-place suffix sums on the tail.
(require '[clojure.string :as str])

(defn phase [^longs v]
  (let [n (alength v)
        pre (long-array (inc n))
        out (long-array n)]
    (dotimes [j n] (aset pre (inc j) (+ (aget pre j) (aget v j))))   ; pre[j] = sum of v[0..j)
    (let [block (fn ^long [^long a ^long b] (- (aget pre (min a n)) (aget pre (min b n))))]
      (dotimes [i n]
        (let [m (inc i)]
          ;; + on [m-1, 2m-1), - on [3m-1, 4m-1), period 4m
          (aset out i
                (loop [s (dec m) acc 0]
                  (if (>= s n) (rem (Math/abs acc) 10)
                    (recur (+ s (* 4 m)) (- (+ acc (block (+ s m) s)) (block (+ s (* 3 m)) (+ s (* 2 m)))))))))))
    out))

(defn suffix-phase! [^longs v]
  (loop [i (dec (alength v)) s 0]
    (when (>= i 0)
      (let [s (rem (+ s (aget v i)) 10)]
        (aset v i s)
        (recur (dec i) s)))))

(defn -main [path]
  (let [text (str/trim (slurp path))
        digits (long-array (map #(- (int %) 48) text))
        cnt (alength digits)
        offset (parse-long (str "0" (subs text 0 7)))   ; "0" prefix: parse as decimal digits
        n (* 10000 cnt)
        tail (long-array (map #(aget digits (mod % cnt)) (range offset n)))
        p1 (loop [d digits k 0] (if (= k 100) d (recur (phase d) (inc k))))]
    (println "part1" (apply str (take 8 p1)))
    (dotimes [_ 100] (suffix-phase! tail))
    (println "part2" (apply str (take 8 tail)))))

(-main (first *command-line-args*))
