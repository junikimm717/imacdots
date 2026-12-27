#!/bin/bash

# CPU (summed over cores, scaled to 0-100) and memory in use
# (active + wired + compressed), as a percentage of physical RAM.

NCPU=$(sysctl -n hw.ncpu)
CPU=$(ps -A -o %cpu= | awk -v n="$NCPU" '{s+=$1} END {v=s/n; if (v>100) v=100; printf "%d", v}')

MEM=$(vm_stat | awk -v total="$(sysctl -n hw.memsize)" '
  /page size of/          {ps=$8}
  /Pages active/          {a=$3}
  /Pages wired down/      {w=$4}
  /occupied by compressor/{c=$5}
  END {printf "%d", (a+w+c)*ps*100/total}')

sketchybar --set cpu label="$(printf '%d%%  󰍛 %d%%' "$CPU" "$MEM")" \
           --push cpu_graph "$(echo "$CPU" | awk '{printf "%.2f", $1/100}')"
