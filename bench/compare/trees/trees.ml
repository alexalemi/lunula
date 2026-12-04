type t = Leaf | Node of t * t
let rec mk d = if d = 0 then Node (Leaf, Leaf) else Node (mk (d - 1), mk (d - 1))
let rec chk = function Leaf -> 0 | Node (Leaf, _) -> 1 | Node (l, r) -> 1 + chk l + chk r
let () = let s = ref 0 in for _ = 1 to 40 do s := !s + chk (mk 16) done; Printf.printf "%d\n" !s
