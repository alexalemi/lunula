#!/bin/sh
# usage: run.sh NN  -- runs dNN.lun on the default input, prints output and wall ms
d=$(dirname "$0")
s=$(date +%s%N)
timeout 120 /home/alemi/projects/lunula/lunula "$d/d$1.lun" ${2:+"$2"}
r=$?
e=$(date +%s%N)
echo "exit $r, $(( (e-s)/1000000 )) ms"
