(defn sieve [n] (def v (array/new-filled n true)) (var i 2) (while (< (* i i) n) (if (v i) (do (var j (* i i)) (while (< j n) (put v j false) (+= j i)))) (++ i)) v)
(var c -2) (each x (sieve 2000000) (if x (++ c))) (print c)
