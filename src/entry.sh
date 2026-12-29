#!/bin/sh
# Start-up choice "Move 8 tracks": plays an animation while the screen would be black,
# starts Schwung as usual, then opens the 8 Tracks module once, which raises the
# maximum and closes itself.
# On a Move or Schwung version it was not tested with, it only starts Schwung.
# If anything here fails, the Move still starts as plain Schwung.
SCHWUNG_DIR="${SCHWUNG_DIR:-/data/UserData/schwung}"
CONTROL="${CONTROL:-/dev/shm/schwung-control}"
MOVE="${MOVE:-/opt/move/MoveOriginal}"
STEP="${STEP:-4}"        # seconds between tries
LIMIT="${LIMIT:-12}"     # longest wait for the end of Schwung's logo
HERE="${0%/*}"
STARTED="$HERE/started"  # written by the module

# Move 2.1.6, by the build id inside its program, and the Schwung version.
# Keep both in step with BUILD_ID and SCHWUNG_OK in dsp.c.
MOVE_OK=1115f15680b9a8d0f134e1208dc9e5f30471ed66
SCHWUNG_OK=1.12.0
move=$(dd if="$MOVE" bs=1 skip=844 count=20 2>/dev/null | hexdump -v -e '1/1 "%02x"')
schwung=$(head -n 1 "$SCHWUNG_DIR/host/version.txt" 2>/dev/null | tr -d ' \r')

rm -f "$STARTED"

if [ "$move" != "$MOVE_OK" ] || [ "$schwung" != "$SCHWUNG_OK" ]; then
    echo "not started: Move build $move, Schwung $schwung" > "$HERE/last-start.txt"
    exec "$SCHWUNG_DIR/schwung-entry.sh"
fi

# Lets go of the screen before Move needs it; see octopus.c. Notes its times in the file.
# Anything named octopus-off in this folder, a file or a folder, switches it off.
if [ -x "$HERE/octopus" ] && [ ! -e "$HERE/octopus-off" ]; then
    "$HERE/octopus" "$HERE/last-start.txt" </dev/null >/dev/null 2>&1 &
fi

# Asks only when Schwung's logo has gone: its end hands the screen back to Move, and
# a module opened at that moment stays hidden. Byte 0 of the shared file is 1 while
# Schwung has the screen, byte 22 is 0 when no module is open, and byte 56 = 1 asks
# for the tool named in open_tool_cmd.json. Written in place: the file is shared.
python3 -c '
import os, sys, time
control, started, request, step, limit = sys.argv[1], sys.argv[2], sys.argv[3], float(sys.argv[4]), float(sys.argv[5])

def read():
    try:
        with open(control, "rb") as f:
            c = f.read(57)
        return c if len(c) == 57 else None
    except OSError:
        return None

end = time.monotonic() + limit
seen = False   # an old file can still hold 0 before Schwung shows its logo
off = 0
while time.monotonic() < end and off < 2:
    c = read()
    if c and c[0]:
        seen, off = True, 0
    elif c and seen:
        off += 1
    time.sleep(0.05)

for n in range(12):
    if os.path.exists(started):   # written by the module
        break
    c = read()
    if c and c[22] == 0:
        with open(request, "w") as f:
            f.write("{\"file_path\": \"startup\", \"tool_id\": \"eight-tracks\"}")
        with open(control, "r+b", buffering=0) as f:
            f.seek(56)
            f.write(b"\1")
    time.sleep(step)
' "$CONTROL" "$STARTED" "$SCHWUNG_DIR/open_tool_cmd.json" "$STEP" "$LIMIT" >/dev/null 2>&1 &

exec "$SCHWUNG_DIR/schwung-entry.sh"
