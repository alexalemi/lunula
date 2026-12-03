# Janet numbers are doubles; every value here stays below 2^53, so the sum is exact
(defn run [n]
  (var x 1) (var s 0)
  (for i 0 n (set x (mod (+ (* x 75) 74) 65537)) (+= s x))
  s)
(print (run 30000000))
