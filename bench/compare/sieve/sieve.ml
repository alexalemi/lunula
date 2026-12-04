let sieve n = let v = Array.make n true in let i = ref 2 in
  while !i * !i < n do (if v.(!i) then (let j = ref (!i * !i) in while !j < n do v.(!j) <- false; j := !j + !i done)); incr i done; v
let () = let v = sieve 10000000 in Printf.printf "%d\n" (Array.fold_left (fun a x -> if x then a + 1 else a) (-2) v)
