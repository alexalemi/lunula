#lang racket/base
(define (run n)
  (let lp ((i 0) (x 1) (s 0))
    (if (< i n)
        (let ((y (modulo (+ (* x 75) 74) 65537))) (lp (+ i 1) y (+ s y)))
        s)))
(display (run 30000000)) (newline)
