(* AoC 2015 day 10: look-and-say, 40 and 50 rounds, on an array of digits *)
let say ds =
  let n = Array.length ds in
  let o = Array.make (2 * n + 2) 0 in
  let m = ref 0 and i = ref 0 in
  while !i < n do
    let j = ref !i in
    while !j < n && ds.(!j) = ds.(!i) do incr j done;
    o.(!m) <- !j - !i; o.(!m + 1) <- ds.(!i); m := !m + 2; i := !j
  done;
  Array.sub o 0 !m

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = really_input_string ic (in_channel_length ic) in
  close_in ic;
  let l = ref [] in
  String.iter (fun c -> if c >= '0' && c <= '9' then l := (Char.code c - 48) :: !l) s;
  let start = Array.of_list (List.rev !l) in
  let rounds ds n = let d = ref ds in for _ = 1 to n do d := say !d done; !d in
  let d40 = rounds start 40 in
  Printf.printf "part1 %d\n" (Array.length d40);
  Printf.printf "part2 %d\n" (Array.length (rounds d40 10))
