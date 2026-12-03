#lang racket/base
(define (mk d) (if (= d 0) (cons #f #f) (cons (mk (- d 1)) (mk (- d 1)))))
(define (chk t) (if (car t) (+ 1 (chk (car t)) (chk (cdr t))) 1))
(display (let lp ((i 0) (s 0)) (if (< i 40) (lp (+ i 1) (+ s (chk (mk 16)))) s))) (newline)
