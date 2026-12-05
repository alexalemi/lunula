(* AoC 2019 day 16: Flawed Frequency Transmission; part 1 by prefix sums per phase, part 2 by in-place suffix sums on the tail. *)
let phase v =
  let n = Array.length v in
  let pre = Array.make (n + 1) 0 in
  for j = 0 to n - 1 do pre.(j + 1) <- pre.(j) + v.(j) done;   (* pre.(j) = sum of v[0..j) *)
  let block a b = pre.(min a n) - pre.(min b n) in
  Array.init n (fun i ->
      let m = i + 1 in
      (* + on [m-1, 2m-1), - on [3m-1, 4m-1), period 4m *)
      let rec again s acc =
        if s >= n then abs acc mod 10
        else again (s + 4 * m) (acc + block (s + m) s - block (s + 3 * m) (s + 2 * m)) in
      again (m - 1) 0)

let suffix_phase v =
  let s = ref 0 in
  for i = Array.length v - 1 downto 0 do
    s := (!s + v.(i)) mod 10;
    v.(i) <- !s
  done

let digits_str v = String.init (min 8 (Array.length v)) (fun i -> Char.chr (48 + v.(i)))

let () =
  let ic = open_in_bin Sys.argv.(1) in
  let text = String.trim (really_input_string ic (in_channel_length ic)) in
  close_in ic;
  let digits = Array.init (String.length text) (fun i -> Char.code text.[i] - 48) in
  let cnt = Array.length digits in
  let offset = int_of_string ("0u" ^ String.sub text 0 7) in
  let n = 10000 * cnt in
  let tail = Array.init (n - offset) (fun k -> digits.((offset + k) mod cnt)) in
  let d = ref digits in
  for _ = 1 to 100 do d := phase !d done;
  Printf.printf "part1 %s\n" (digits_str !d);
  for _ = 1 to 100 do suffix_phase tail done;
  Printf.printf "part2 %s\n" (digits_str tail)
