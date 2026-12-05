(* AoC 2017 day 22: a virus walking an infinite grid. The grid is a hash table of (x, y) to state. *)
(* states: 0 clean, 1 weakened, 2 infected, 3 flagged *)
let turns = [| 3; 0; 1; 2 |]                 (* how many right turns *)
let dxs = [| 0; 1; 0; -1 |] and dys = [| -1; 0; 1; 0 |]   (* up right down left *)

let bursts grid n next =
  let grid = Hashtbl.copy grid in
  let rec go x y d i infections =
    if i = n then infections
    else begin
      let s = try Hashtbl.find grid (x, y) with Not_found -> 0 in
      let d = (d + turns.(s)) mod 4 in
      let s2 = next.(s) in
      Hashtbl.replace grid (x, y) s2;
      go (x + dxs.(d)) (y + dys.(d)) d (i + 1) (if s2 = 2 then infections + 1 else infections)
    end in
  go 0 0 0 0 0

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let rows = Array.of_list (String.split_on_char '\n' (String.trim (really_input_string ic (in_channel_length ic)))) in
  let h = Array.length rows / 2 in
  let grid = Hashtbl.create 1024 in
  Array.iteri (fun y row -> String.iteri (fun x c -> if c = '#' then Hashtbl.replace grid (x - h, y - h) 2) row) rows;
  Printf.printf "part1 %d\n" (bursts grid 10000 [| 2; 0; 0; 0 |]);
  Printf.printf "part2 %d\n" (bursts grid 10000000 [| 1; 2; 3; 0 |])
