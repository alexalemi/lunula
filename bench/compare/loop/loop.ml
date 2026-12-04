let run n = let x = ref 1 and s = ref 0 in for _ = 1 to n do x := (!x * 75 + 74) mod 65537; s := !s + !x done; !s
let () = Printf.printf "%d\n" (run 30000000)
