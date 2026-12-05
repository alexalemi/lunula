(* AoC 2018 day 18: lumber collection automaton. Part 2 finds the cycle in the sequence of grids. *)
let step w h g =
  Bytes.init (w * h) (fun i ->
      let x = i mod w and y = i / w in
      let tree = ref 0 and yard = ref 0 in
      for dy = -1 to 1 do
        for dx = -1 to 1 do
          let a = x + dx and b = y + dy in
          if not (dx = 0 && dy = 0) && a >= 0 && a < w && b >= 0 && b < h then
            match Bytes.get g (b * w + a) with
            | '|' -> incr tree
            | '#' -> incr yard
            | _ -> ()
        done
      done;
      match Bytes.get g i with
      | '.' -> if !tree >= 3 then '|' else '.'
      | '|' -> if !yard >= 3 then '#' else '|'
      | _ -> if !yard >= 1 && !tree >= 1 then '#' else '.')

let value g =
  let t = ref 0 and y = ref 0 in
  Bytes.iter (function '|' -> incr t | '#' -> incr y | _ -> ()) g;
  !t * !y

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let text = String.trim (really_input_string ic (in_channel_length ic)) in
  close_in ic;
  let rows = String.split_on_char '\n' text in
  let w = String.length (List.hd rows) and h = List.length rows in
  let g0 = Bytes.of_string (String.concat "" rows) in
  let target = 1000000000 in
  (* seen: grid -> minute; stops at the first repeat *)
  let seen : (string, int) Hashtbl.t = Hashtbl.create 1024 in
  let gs = ref [] and count = ref 0 in
  let rec again g =
    let key = Bytes.to_string g in
    match Hashtbl.find_opt seen key with
    | Some s -> s
    | None ->
      Hashtbl.add seen key !count;
      gs := g :: !gs;
      incr count;
      again (step w h g) in
  let start = again g0 in
  let gs = Array.of_list (List.rev !gs) in
  let period = Array.length gs - start in
  Printf.printf "part1 %d\n" (value gs.(10));
  Printf.printf "part2 %d\n" (value gs.(start + (target - start) mod period))
