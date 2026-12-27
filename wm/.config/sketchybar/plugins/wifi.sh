#!/bin/bash

# Live down/up throughput on the default interface, plus the SSID when macOS
# doesn't redact it. Runs every few seconds; the previous byte counters are
# kept in a state file to compute the rate.

IFACE=$(route -n get default 2>/dev/null | awk '/interface:/ {print $2}')
if [ -z "$IFACE" ]; then
  sketchybar --set $NAME label="offline"
  exit 0
fi

STATE="${TMPDIR:-/tmp}/sketchybar_net_$IFACE"
NOW=$(date +%s)
read -r RX TX < <(netstat -ibn -I "$IFACE" | awk '/<Link#/ {print $7, $10; exit}')

if [ -f "$STATE" ]; then
  read -r PNOW PRX PTX < "$STATE"
else
  PNOW=$NOW PRX=$RX PTX=$TX
fi
echo "$NOW $RX $TX" > "$STATE"

DT=$((NOW - PNOW)); [ "$DT" -le 0 ] && DT=1

human() {
  awk -v b="$1" 'BEGIN {
    if (b < 1024) printf "%4dB", b
    else if (b < 1048576) printf "%4.0fK", b/1024
    else if (b < 1073741824) printf "%4.1fM", b/1048576
    else printf "%4.1fG", b/1073741824
  }'
}

DOWN=$(human $(((RX - PRX) / DT)))
UP=$(human $(((TX - PTX) / DT)))

SSID=$(ipconfig getsummary "$IFACE" 2>/dev/null | awk -F' SSID : ' '/ SSID : / {print $2}')
case "$SSID" in
  ""|"<redacted>") PREFIX="" ;;
  *) PREFIX="$SSID  " ;;
esac

sketchybar --set $NAME label="${PREFIX}󰇚${DOWN} 󰕒${UP}"
