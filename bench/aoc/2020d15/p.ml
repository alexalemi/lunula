(* AoC 2020 day 15: the memory game; seen.(x) is the turn x was last spoken (0 = never), 30M turns. *)
let play start n =
  let k = Array.length start in
  let seen = Array.make n 0 in
  for i = 0 to k - 2 do seen.(start.(i)) <- i + 1 done;
  let rec turn t x =
    if t = n then x
    else begin
      let prev = seen.(x) in
      seen.(x) <- t;
      turn (t + 1) (if prev = 0 then 0 else t - prev)
    end in
  turn k start.(k - 1)

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = really_input_string ic (in_channel_length ic) in
  close_in ic;
  let start = String.split_on_char ',' (String.trim s)
              |> List.map (fun x -> int_of_string (String.trim x)) |> Array.of_list in
  Printf.printf "part1 %d\n" (play start 2020);
  Printf.printf "part2 %d\n" (play start 30000000)
