# a mutable table, Janet's idiom
(defn go [n]
  (def m @{})
  (for i 0 n (let [k (mod (* i 7919) 100003)] (put m k (+ 1 (get m k 0)))))
  m)
(def m (go 5000000))
(print (length m) " " (m 0) " " (m 99999))
