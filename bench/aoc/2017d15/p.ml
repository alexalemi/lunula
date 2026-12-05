(* AoC 2017 day 15: two generators; count pairs whose low 16 bits agree. *)
let gen x f = x * f mod 2147483647
let rec gen_multiple x f m = let y = gen x f in if y mod m = 0 then y else gen_multiple y f m

let judge a b n step_a step_b =
  let rec go a b i hits =
    if i = n then hits
    else
      let a = step_a a and b = step_b b in
      go a b (i + 1) (if a land 0xffff = b land 0xffff then hits + 1 else hits) in
  go a b 0 0

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = really_input_string ic (in_channel_length ic) in
  let nums = ref [] and cur = ref (-1) in
  String.iter (fun c ->
    if c >= '0' && c <= '9' then cur := (if !cur < 0 then 0 else !cur) * 10 + Char.code c - 48
    else if !cur >= 0 then (nums := !cur :: !nums; cur := -1)) s;
  if !cur >= 0 then nums := !cur :: !nums;
  match List.rev !nums with
  | a :: b :: _ ->
    Printf.printf "part1 %d\n" (judge a b 40000000 (fun x -> gen x 16807) (fun x -> gen x 48271));
    Printf.printf "part2 %d\n" (judge a b 5000000 (fun x -> gen_multiple x 16807 4) (fun x -> gen_multiple x 48271 8))
  | _ -> failwith "bad input"
