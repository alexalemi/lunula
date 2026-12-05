(* AoC 2015 day 20: first house with at least N presents, by a sieve over the elves *)
let sieve limit per maxv =
  let h = Array.make (limit + 1) 0 in
  for e = 1 to limit do
    let last = min limit (e * maxv) in
    let x = ref e in
    while !x <= last do
      h.(!x) <- h.(!x) + per * e;
      x := !x + e
    done
  done;
  h

let first_house h target =
  let x = ref 1 in
  while h.(!x) < target do incr x done;
  !x

let () =
  let ic = open_in Sys.argv.(1) in
  let target = int_of_string (String.trim (input_line ic)) in
  close_in ic;
  let limit = target / 10 in
  Printf.printf "part1 %d\n" (first_house (sieve limit 10 limit) target);
  Printf.printf "part2 %d\n" (first_house (sieve limit 11 50) target)
