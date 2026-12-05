; AoC 2017 day 15: two generators; count pairs whose low 16 bits agree.
(defn gen ^long [^long x ^long f] (rem (* x f) 2147483647))
(defn gen-multiple ^long [^long x ^long f ^long m]
  (let [y (gen x f)] (if (zero? (rem y m)) y (recur y f m))))

(defn judge [a b n step-a step-b]
  (loop [a (long a) b (long b) i 0 hits 0]
    (if (= i n) hits
      (let [a (long (step-a a)) b (long (step-b b))]
        (recur a b (inc i) (if (= (bit-and a 0xffff) (bit-and b 0xffff)) (inc hits) hits))))))

(defn main []
  (let [[a b] (map parse-long (re-seq #"\d+" (slurp (first *command-line-args*))))]
    (println "part1" (judge a b 40000000 #(gen % 16807) #(gen % 48271)))
    (println "part2" (judge a b 5000000 #(gen-multiple % 16807 4) #(gen-multiple % 48271 8)))))
(main)
