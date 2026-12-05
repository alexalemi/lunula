(* AoC 2018 day 14: the recipe scoreboard, a byte array of digits grown until the answer appears (tens of millions for part 2). *)
let board = ref (Bytes.create 65536)
let cnt = ref 0

let push d =
  if !cnt = Bytes.length !board then begin
    let nb = Bytes.create (2 * !cnt) in
    Bytes.blit !board 0 nb 0 !cnt;
    board := nb
  end;
  Bytes.unsafe_set !board !cnt (Char.unsafe_chr d);
  incr cnt

let ends_with pat at =
  let n = Array.length pat in
  let s = at - n in
  s >= 0 &&
  (let rec again i = i = n || (Char.code (Bytes.get !board (s + i)) = pat.(i) && again (i + 1)) in
   again 0)

(* grows the board until (done_ n) gives a value *)
let run_until done_ =
  board := Bytes.create 65536;
  cnt := 0;
  push 3; push 7;
  let rec again a b =
    let ra = Char.code (Bytes.get !board a) and rb = Char.code (Bytes.get !board b) in
    let t = ra + rb in
    if t >= 10 then (push 1; push (t - 10)) else push t;
    let n = !cnt in
    match done_ n with
    | Some r -> r
    | None -> again ((a + ra + 1) mod n) ((b + rb + 1) mod n) in
  again 0 1

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = String.trim (really_input_string ic (in_channel_length ic)) in
  close_in ic;
  let n = int_of_string s in
  let pat = Array.init (String.length s) (fun i -> Char.code s.[i] - 48) in
  let plen = Array.length pat in
  let p1 = run_until (fun c ->
      if c >= n + 10 then
        Some (String.init 10 (fun i -> Char.chr (48 + Char.code (Bytes.get !board (n + i)))))
      else None) in
  Printf.printf "part1 %s\n" p1;
  let p2 = run_until (fun c ->
      if ends_with pat c then Some (c - plen)
      else if ends_with pat (c - 1) then Some (c - 1 - plen)
      else None) in
  Printf.printf "part2 %d\n" p2
