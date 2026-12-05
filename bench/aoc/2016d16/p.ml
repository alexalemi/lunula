(* AoC 2016 day 16: dragon curve data and its checksum, as a byte array grown by doubling. *)
let dragon a n =
  let b = Bytes.make (2 * n + 1) '\000' in
  Bytes.blit a 0 b 0 n;
  for i = n - 1 downto 0 do
    Bytes.unsafe_set b (n + 1 + (n - 1 - i)) (if Bytes.get a i = '\000' then '\001' else '\000')
  done;
  b

let rec fill a n len = if n >= len then (a, len) else fill (dragon a n) (2 * n + 1) len

let checksum v n =
  let chunk = ref 1 in
  while (n / !chunk) land 1 = 0 do chunk := !chunk * 2 done;
  let chunk = !chunk in
  let buf = Buffer.create 32 in
  for k = 0 to n / chunk - 1 do
    let s = ref 0 in
    for i = k * chunk to (k + 1) * chunk - 1 do s := !s + Char.code (Bytes.unsafe_get v i) done;
    Buffer.add_char buf (if !s land 1 = 0 then '1' else '0')
  done;
  Buffer.contents buf

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let s = String.trim (really_input_string ic (in_channel_length ic)) in
  let a = Bytes.init (String.length s) (fun i -> if s.[i] = '1' then '\001' else '\000') in
  let n0 = Bytes.length a in
  let go label len = let (v, n) = fill a n0 len in Printf.printf "%s %s\n" label (checksum v n) in
  go "part1" 272;
  go "part2" 35651584
