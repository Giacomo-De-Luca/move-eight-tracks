#!/bin/sh
# Removes 8 Tracks from a Move over SSH. Use it only when Schwung Manager
# (http://move.local:7700) can't: its own Uninstall button does the same.
#
#   sh uninstall.sh [address]      address: move.local unless given
#
# It removes only what 8 Tracks installed. Sets, Schwung and Move's own software
# are left alone. Nothing is restarted: do that yourself afterwards.
set -e
HOST="${1:-move.local}"
SSH="${SSH:-ssh}"

"$SSH" "ableton@$HOST" sh -s <<'ON_MOVE'
set -e
DATA="${DATA:-/data/UserData}"
targets="$DATA/boot-targets"
found=0

# eight-tracks-test is the name the test versions before 0.1.0 had.
for id in eight-tracks eight-tracks-test; do
    dir="$DATA/schwung/modules/tools/$id"
    if [ -d "$dir" ]; then
        rm -rf "$dir"
        echo "Removed the module $id"
        found=1
    fi
done

if [ -d "$targets/eight-tracks" ]; then
    rm -rf "$targets/eight-tracks"
    echo "Removed \"Move 8 tracks\" from the start-up menu"
    found=1
fi

if [ "$(tr -d ' \r\n' < "$targets/default" 2>/dev/null)" = "eight-tracks" ]; then
    echo schwung > "$targets/default"
    echo "The start-up choice is Schwung again"
fi

# Schwung's file for opening a tool; removed only if it still names this one.
request="$DATA/schwung/open_tool_cmd.json"
if grep -q '"tool_id": *"eight-tracks' "$request" 2>/dev/null; then rm -f "$request"; fi

sync
if [ "$found" = 1 ]; then
    echo "Done. Now switch the Move off and on: until then it keeps running with 8 tracks."
else
    echo "8 Tracks is not installed on this Move."
fi
ON_MOVE
