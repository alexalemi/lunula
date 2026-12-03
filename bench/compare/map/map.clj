;; transient hash map (what `frequencies` uses internally); the persistent version is map-persistent.clj
(defn go [^long n]
  (persistent!
   (loop [i 0 m (transient {})]
     (if (< i n)
       (let [k (mod (* i 7919) 100003)] (recur (inc i) (assoc! m k (inc (get m k 0)))))
       m))))
(defn run [] (let [m (go 5000000)] [(count m) (get m 0) (get m 99999)]))
(when-not (System/getenv "NOMAIN") (apply println (run)))
