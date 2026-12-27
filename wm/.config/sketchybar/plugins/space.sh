#!/bin/bash

# Colors every workspace item in one pass, in three states:
#   focused  - red border and icon
#   occupied - filled box, bright icon
#   empty    - no box, dim icon
# Triggered by aerospace_workspace_change (which passes FOCUSED_WORKSPACE) and
# aerospace_focus_change (windows opened, closed or moved).

# One workspace switch fires three events. Draw the workspace change right
# away; let the others settle, so that only the last of a burst does the work.
case "$SENDER" in
  aerospace_focus_change|front_app_switched)
    TOKEN="${TMPDIR:-/tmp}/sketchybar_space_token"
    echo $$ > "$TOKEN"
    sleep 0.05
    read -r LAST < "$TOKEN"
    [ "$LAST" = "$$" ] || exit 0
    ;;
esac

FOCUSED=$FOCUSED_WORKSPACE
OCCUPIED=" "
while IFS='|' read -r sid focused; do
  OCCUPIED+="$sid "
  [ -z "$FOCUSED_WORKSPACE" ] && [ "$focused" = true ] && FOCUSED=$sid
done < <(aerospace list-workspaces --monitor all --empty no \
           --format '%{workspace}|%{workspace-is-focused}')

# The focused workspace has no windows, so it was not in the list above.
[ -z "$FOCUSED" ] && FOCUSED=$(aerospace list-workspaces --focused)

args=()
for sid in 1 2 3 4 5 6 7 8 9; do
  if [ "$sid" = "$FOCUSED" ]; then
    args+=(--set space.$sid background.drawing=on icon.color=0xffe5323e
      background.color=0xff1a1010 background.border_color=0xffe5323e background.border_width=2)
  elif [[ "$OCCUPIED" == *" $sid "* ]]; then
    args+=(--set space.$sid background.drawing=on icon.color=0xffe9dcd6
      background.color=0xff1a1010 background.border_color=0xff4a2626 background.border_width=2)
  else
    args+=(--set space.$sid background.drawing=off icon.color=0xff5c3a37)
  fi
done

sketchybar "${args[@]}"
