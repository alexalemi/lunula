#!/bin/sh
# Answers agreed with babashka running clove/benchmarks/aoc ; 2020d18 also checks an assertion in the original.
cd "$(dirname "$0")/.."
check(){ got=$(./lunula aoc/$1.lun 2>&1 | tr '\n' ' '); [ "$got" = "$2 " ] || { echo "AOC $1: got $got want $2"; exit 1; }; }
check 2015d06 "lit 172956"; check 2015d18 "on 0"; check 2018d01 "twice 6"; check 2019d06 "orbits 25"
check 2020d10 "r [8 225]"; check 2020d18 "r 21 136"; check 2021d04 "score 780"; check 2021d06 "d80 7372 d256 33591144478"
check 2021d09 "risk 23 basins 85184"; check 2021d15 "risk 47"
echo "aoc ok"
