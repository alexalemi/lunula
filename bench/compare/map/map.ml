let go n = let m = Hashtbl.create 16 in
  for i = 0 to n - 1 do let k = (i * 7919) mod 100003 in
    Hashtbl.replace m k (1 + (try Hashtbl.find m k with Not_found -> 0)) done; m
let () = let m = go 5000000 in Printf.printf "%d %d %d\n" (Hashtbl.length m) (Hashtbl.find m 0) (Hashtbl.find m 99999)
