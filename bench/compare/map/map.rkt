#lang racket/base
(define (go n)
  (let ((m (make-hasheqv)))
    (for ((i (in-range n))) (hash-update! m (modulo (* i 7919) 100003) add1 0))
    m))
(let ((m (go 5000000)))
  (printf "~a ~a ~a\n" (hash-count m) (hash-ref m 0) (hash-ref m 99999)))
