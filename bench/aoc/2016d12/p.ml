(* AoC 2016 day 12: assembunny. Registers a b c d; an operand is a register index or a number. *)
type operand = Reg of int | Num of int
type ins = Cpy of operand * int | Inc of int | Dec of int | Jnz of operand * operand

let operand s =
  match s with
  | "a" -> Reg 0 | "b" -> Reg 1 | "c" -> Reg 2 | "d" -> Reg 3
  | _ -> Num (int_of_string s)

let reg = function Reg r -> r | Num _ -> failwith "reg expected"

let parse l =
  match String.split_on_char ' ' l with
  | ["cpy"; x; y] -> Cpy (operand x, reg (operand y))
  | ["inc"; x] -> Inc (reg (operand x))
  | ["dec"; x] -> Dec (reg (operand x))
  | ["jnz"; x; y] -> Jnz (operand x, operand y)
  | _ -> failwith "bad instruction"

let run prog r =
  let n = Array.length prog in
  let v r = function Reg x -> r.(x) | Num x -> x in
  let pc = ref 0 in
  while !pc < n do
    (match prog.(!pc) with
     | Cpy (x, y) -> r.(y) <- v r x; incr pc
     | Inc x -> r.(x) <- r.(x) + 1; incr pc
     | Dec x -> r.(x) <- r.(x) - 1; incr pc
     | Jnz (x, y) -> if v r x = 0 then incr pc else pc := !pc + v r y)
  done;
  r.(0)

let () =
  let ic = open_in Sys.argv.(1) in
  let lines = ref [] in
  (try while true do
     let l = String.trim (input_line ic) in
     if l <> "" then lines := l :: !lines
   done with End_of_file -> ());
  close_in ic;
  let prog = Array.of_list (List.rev_map parse !lines) in
  Printf.printf "part1 %d\n" (run prog [|0; 0; 0; 0|]);
  Printf.printf "part2 %d\n" (run prog [|0; 0; 1; 0|])
