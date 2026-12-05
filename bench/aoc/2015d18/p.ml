(* AoC 2015 day 18: Game of Life on a 100x100 grid, a flat array of 0/1 *)
let n = 100

let step g =
  Array.init (n * n) (fun i ->
    let r = i / n and c = i mod n in
    let s = ref 0 in
    for dr = -1 to 1 do
      for dc = -1 to 1 do
        if not (dr = 0 && dc = 0) then begin
          let rr = r + dr and cc = c + dc in
          if rr >= 0 && rr < n && cc >= 0 && cc < n then s := !s + g.(rr * n + cc)
        end
      done
    done;
    if !s = 3 || (!s = 2 && g.(i) = 1) then 1 else 0)

let stuck g =
  let g = Array.copy g in
  List.iter (fun i -> g.(i) <- 1) [0; n - 1; n * (n - 1); n * n - 1]; g

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = really_input_string ic (in_channel_length ic) in
  close_in ic;
  let b = Buffer.create 10000 in
  String.iter (fun c -> if c <> '\n' && c <> '\r' then Buffer.add_char b c) (String.trim s);
  let str = Buffer.contents b in
  let g = Array.init (String.length str) (fun i -> if str.[i] = '#' then 1 else 0) in
  let run g f = let g = ref g in for _ = 1 to 100 do g := f !g done; !g in
  let sum = Array.fold_left (+) 0 in
  Printf.printf "part1 %d\n" (sum (run g step));
  Printf.printf "part2 %d\n" (sum (run (stuck g) (fun g -> stuck (step g))))
