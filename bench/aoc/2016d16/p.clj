; AoC 2016 day 16: dragon curve data and its checksum, as a byte array grown by doubling.
(require '[clojure.string :as str])

(defn dragon [^bytes a]                 ; a, 0, then a reversed and flipped
  (let [n (alength a) b (byte-array (inc (* 2 n)))]
    (loop [i 0] (when (< i n) (aset b i (aget a i)) (recur (inc i))))
    (loop [i (dec n) j (inc n)]
      (when (>= i 0) (aset b j (byte (- 1 (aget a i)))) (recur (dec i) (inc j))))
    b))

(defn fill [a len] (loop [a a] (if (>= (alength ^bytes a) len) a (recur (dragon a)))))

(defn checksum [^bytes v n]
  (let [chunk (loop [c 1] (if (odd? (quot n c)) c (recur (* 2 c))))]
    (apply str (map (fn [k]
                      (let [s (loop [i (* k chunk) s 0]
                                (if (< i (* (inc k) chunk)) (recur (inc i) (+ s (aget v i))) s))]
                        (if (even? s) 1 0)))
                    (range (quot n chunk))))))

(defn main []
  (let [a (byte-array (map #(- (int %) 48) (str/trim (slurp (first *command-line-args*)))))]
    (println "part1" (checksum (fill a 272) 272))
    (println "part2" (checksum (fill a 35651584) 35651584))))
(main)
