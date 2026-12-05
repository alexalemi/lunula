;; AoC 2015 day 20: first house with at least N presents, by a sieve over the elves
(require '[clojure.string :as str])

(defn sieve [^long limit ^long per ^long max-visits]
  (let [houses (long-array (inc limit))]
    (loop [e 1]
      (when (<= e limit)
        (let [last-h (min limit (* e max-visits))]
          (loop [h e]
            (when (<= h last-h)
              (aset houses h (+ (aget houses h) (* per e)))
              (recur (+ h e)))))
        (recur (inc e))))
    houses))

(defn first-house [^longs houses ^long target]
  (loop [h 1] (if (>= (aget houses h) target) h (recur (inc h)))))

(let [target (parse-long (str/trim (slurp (first *command-line-args*))))
      limit (quot target 10)]
  (println "part1" (first-house (sieve limit 10 limit) target))
  (println "part2" (first-house (sieve limit 11 50) target)))
