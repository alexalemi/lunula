(defn fib ^long [^long n] (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))
(defn run [] (fib 35))
(when-not (System/getenv "NOMAIN") (println (run)))
