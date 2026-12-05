(* AoC 2023 day 17: Clumsy Crucible. Dijkstra with a bucket queue (an array of stacks indexed by distance); a state is a cell and the axis it was entered along; each move turns and goes lo..hi steps. *)
let least_heat grid lo hi =
  let h = Array.length grid and w = String.length grid.(0) in
  let done_ = Bytes.make (h * w * 2) '\000' in
  let bk = ref (Array.make 64 []) in
  let push d s =
    if d >= Array.length !bk then begin
      let nb = Array.make (max (2 * Array.length !bk) (d + 1)) [] in
      Array.blit !bk 0 nb 0 (Array.length !bk);
      bk := nb
    end;
    !bk.(d) <- s :: !bk.(d) in
  push 0 0; push 0 1;
  let d = ref 0 and result = ref (-1) in
  while !result < 0 do
    if !d >= Array.length !bk || !bk.(!d) = [] then incr d
    else begin
      match !bk.(!d) with
      | [] -> ()
      | s :: rest ->
        !bk.(!d) <- rest;
        let axis = s land 1 and cell = s lsr 1 in
        let r = cell / w and c = cell mod w in
        if r = h - 1 && c = w - 1 then result := !d
        else if Bytes.get done_ s = '\000' then begin
          Bytes.set done_ s '\001';
          List.iter (fun sign ->
            let dr = if axis = 0 then 0 else sign and dc = if axis = 0 then sign else 0 in
            let cost = ref 0 and k = ref 1 in
            while !k <= hi do
              let r2 = r + !k * dr and c2 = c + !k * dc in
              if r2 < 0 || r2 >= h || c2 < 0 || c2 >= w then k := hi + 1
              else begin
                cost := !cost + Char.code grid.(r2).[c2] - 48;
                if !k >= lo then push (!d + !cost) ((r2 * w + c2) * 2 + (1 - axis));
                incr k
              end
            done) [1; -1]
        end
    end
  done;
  !result

let () =
  let ic = open_in Sys.argv.(1) in
  let rec read acc =
    match input_line ic with
    | l -> let l = String.trim l in if l = "" then read acc else read (l :: acc)
    | exception End_of_file -> List.rev acc in
  let grid = Array.of_list (read []) in
  close_in ic;
  Printf.printf "part1 %d\n" (least_heat grid 1 3);
  Printf.printf "part2 %d\n" (least_heat grid 4 10)
