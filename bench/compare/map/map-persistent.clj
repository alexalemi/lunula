;; persistent hash map, same shape as map.lun
(defn go [^long n]
  (loop [i 0 m {}]
    (if (< i n) (let [k (mod (* i 7919) 100003)] (recur (inc i) (assoc m k (inc (get m k 0))))) m)))
(defn run [] (let [m (go 5000000)] [(count m) (get m 0) (get m 99999)]))
(when-not (System/getenv "NOMAIN") (apply println (run)))
