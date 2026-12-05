(* AoC 2020 day 23: crab cups. Successor array (next[c] = cup after c); 10M moves over 1M cups. *)
let play cups total moves =
  let n = Array.length cups in
  let all i = if i < n then cups.(i) else i + 1 in
  let succ = Array.make (total + 1) 0 in
  for i = 0 to total - 1 do succ.(all i) <- all ((i + 1) mod total) done;
  let cur = ref cups.(0) in
  for _ = 1 to moves do
    let a = succ.(!cur) in let b = succ.(a) in let c = succ.(b) in
    let d = ref (!cur - 1) in
    let continue = ref true in
    while !continue do
      if !d = 0 then d := total;
      if !d = a || !d = b || !d = c then decr d else continue := false
    done;
    let after_c = succ.(c) and after_dest = succ.(!d) in
    succ.(!cur) <- after_c; succ.(c) <- after_dest; succ.(!d) <- a;
    cur := after_c
  done;
  succ

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = String.trim (really_input_string ic (in_channel_length ic)) in
  close_in ic;
  let cups = Array.init (String.length s) (fun i -> Char.code s.[i] - 48) in
  let s1 = play cups 9 100 in
  let s2 = play cups 1000000 10000000 in
  let b = Buffer.create 16 in
  let c = ref s1.(1) in
  while !c <> 1 do Buffer.add_string b (string_of_int !c); c := s1.(!c) done;
  Printf.printf "part1 %s\n" (Buffer.contents b);
  Printf.printf "part2 %d\n" (s2.(1) * s2.(s2.(1)))
