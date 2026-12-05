(* AoC 2024 day 6: the guard's walk; part 2 puts an obstacle on each visited cell and looks for a loop. Positions are ints into the text (row stride w+1); loop detection remembers states only at turns. *)
let () =
  let ic = open_in_bin Sys.argv.(1) in
  let text = really_input_string ic (in_channel_length ic) in
  close_in ic;
  let n = String.length text in
  let w = String.index text '\n' in
  let start = String.index text '^' in
  let steps = [| -(w + 1); 1; w + 1; -1 |] in
  let turns = Array.make (n * 4) 0 in
  let stamp = ref 0 in
  let visited = Bytes.make n '\000' in
  (* true if the walk loops; when record, marks visited cells *)
  let walk extra record =
    incr stamp;
    if record then Bytes.set visited start '\001';
    let p = ref start and d = ref 0 and result = ref 0 in
    while !result = 0 do
      let nxt = !p + steps.(!d) in
      let ch = if nxt < 0 || nxt >= n then '\n' else String.unsafe_get text nxt in
      if ch = '\n' then result := 1
      else if ch = '#' || nxt = extra then begin
        let key = !p * 4 + !d in
        if turns.(key) = !stamp then result := 2
        else begin turns.(key) <- !stamp; d := (!d + 1) land 3 end
      end else begin
        p := nxt;
        if record then Bytes.set visited nxt '\001'
      end
    done;
    !result = 2 in
  ignore (walk (-1) true);
  let count = ref 0 in
  Bytes.iter (fun c -> if c <> '\000' then incr count) visited;
  Printf.printf "part1 %d\n" !count;
  let loops = ref 0 in
  for p = 0 to n - 1 do
    if Bytes.get visited p <> '\000' && p <> start && walk p false then incr loops
  done;
  Printf.printf "part2 %d\n" !loops
