(* AoC 2017 day 5: jumps through an array of offsets, changed in place as it goes. *)
let steps jumps change =
  let js = Array.copy jumps in
  let n = Array.length js in
  let rec go pc cnt =
    if pc < 0 || pc >= n then cnt
    else begin
      let o = Array.unsafe_get js pc in
      Array.unsafe_set js pc (change o);
      go (pc + o) (cnt + 1)
    end in
  go 0 0

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = String.trim (really_input_string ic (in_channel_length ic)) in
  let jumps = Array.of_list (List.map (fun l -> int_of_string (String.trim l)) (String.split_on_char '\n' s)) in
  Printf.printf "part1 %d\n" (steps jumps (fun o -> o + 1));
  Printf.printf "part2 %d\n" (steps jumps (fun o -> if o >= 3 then o - 1 else o + 1))
