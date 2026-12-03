# a mutable array, Janet's idiom
(defn sieve [n]
  (def v (array/new-filled n true))
  (var i 2)
  (while (< (* i i) n)
    (when (v i) (loop [j :range [(* i i) n i]] (put v j false)))
    (++ i))
  v)
(print (- (count true? (sieve 10000000)) 2))
