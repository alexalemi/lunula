(* AoC 2022 day 20: mixing a circular list. ring holds original indices in current order; each move finds the index, cuts it out and puts it back. *)
let modp a m = let r = a mod m in if r < 0 then r + m else r

let mix nums ring =
  let n = Array.length nums in
  for i = 0 to n - 1 do
    let p = ref 0 in
    while ring.(!p) <> i do incr p done;
    let p = !p in
    let q = modp (p + nums.(i)) (n - 1) in
    if q > p then Array.blit ring (p + 1) ring p (q - p)
    else if q < p then Array.blit ring q ring (q + 1) (p - q);
    ring.(q) <- i
  done

let coords nums ring =
  let n = Array.length nums in
  let z = ref 0 in
  while nums.(ring.(!z)) <> 0 do incr z done;
  List.fold_left (fun s k -> s + nums.(ring.((!z + k) mod n))) 0 [1000; 2000; 3000]

let () =
  let ic = open_in Sys.argv.(1) in
  let rec read acc =
    match input_line ic with
    | l -> let l = String.trim l in if l = "" then read acc else read (int_of_string l :: acc)
    | exception End_of_file -> List.rev acc in
  let nums = Array.of_list (read []) in
  close_in ic;
  let n = Array.length nums in
  let big = Array.map (fun x -> x * 811589153) nums in
  let ring = Array.init n (fun i -> i) in
  mix nums ring;
  Printf.printf "part1 %d\n" (coords nums ring);
  let ring = Array.init n (fun i -> i) in
  for _ = 1 to 10 do mix big ring done;
  Printf.printf "part2 %d\n" (coords big ring)
