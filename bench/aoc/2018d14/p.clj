;; AoC 2018 day 14: the recipe scoreboard, a byte array of digits grown until the answer appears (tens of millions for part 2).
(require '[clojure.string :as str])

(defn ends-with? [^bytes board ^bytes pat ^long at]   ; does pat occur in board ending just before index at?
  (let [n (alength pat) s (- at n)]
    (and (>= s 0)
         (loop [i 0] (or (= i n) (and (= (aget board (+ s i)) (aget pat i)) (recur (inc i))))))))

(defn run-until [done?]               ; grows the board until (done? board n) gives a value
  (loop [^bytes board (doto (byte-array 65536) (aset 0 (byte 3)) (aset 1 (byte 7)))
         n 2 a 0 b 1]
    (let [ra (long (aget board a)) rb (long (aget board b)) t (+ ra rb)
          ^bytes board (if (> (+ n 2) (alength board))
                         (let [nb (byte-array (* 2 (alength board)))]
                           (System/arraycopy board 0 nb 0 n) nb)
                         board)
          n (long n)
          n (if (>= t 10)
              (do (aset board n (byte 1)) (aset board (inc n) (unchecked-byte (- t 10))) (+ n 2))
              (do (aset board n (unchecked-byte t)) (inc n)))]
      (or (done? board n)
          (recur board n (rem (+ a ra 1) n) (rem (+ b rb 1) n))))))

(defn -main [path]
  (let [s (str/trim (slurp path)) n (parse-long s)
        pat (byte-array (map #(- (int %) 48) s))
        plen (alength pat)]
    (println "part1" (run-until (fn [^bytes b c] (when (>= c (+ n 10))
                                                   (apply str (map #(aget b %) (range n (+ n 10))))))))
    (println "part2" (run-until (fn [b c] (cond (ends-with? b pat c) (- c plen)
                                                (ends-with? b pat (dec c)) (- c 1 plen)))))))

(-main (first *command-line-args*))
