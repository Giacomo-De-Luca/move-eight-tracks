#!/bin/sh
# Builds dsp.so and octopus for the Move and packs dist/eight-tracks-module.tar.gz.
# Needs clang, python3 and LLVM's linker: ld.lld, or the rust-lld that comes with Rust.
set -e
cd "$(dirname "$0")/.."
LLD=
if command -v ld.lld >/dev/null 2>&1; then
    LLD=ld.lld
else
    for f in "$HOME"/.rustup/toolchains/*/lib/rustlib/*/bin/rust-lld; do
        # Some toolchains ship one that does not start on its own.
        if "$f" -flavor gnu --version >/dev/null 2>&1; then LLD="$f -flavor gnu"; break; fi
    done
fi
[ -n "$LLD" ] || { echo "No working ld.lld or rust-lld found" >&2; exit 1; }
CLANG="${CLANG:-clang}"
FLAGS="-target aarch64-linux-gnu -O2 -ffreestanding -fno-stack-protector -mno-outline-atomics -Wall -Wextra -Werror"

rm -rf build dist
mkdir -p build dist/eight-tracks

"$CLANG" $FLAGS -fPIC -fvisibility=hidden -I vendor/schwung -c src/dsp.c -o build/dsp.o
$LLD -shared -z noexecstack --hash-style=gnu -soname dsp.so -o dist/eight-tracks/dsp.so build/dsp.o

python3 src/make-frames.py
"$CLANG" $FLAGS -c src/octopus.c -o build/octopus.o
$LLD -static -z noexecstack -s -o dist/eight-tracks/octopus build/octopus.o

cp src/module.json src/ui.js src/help.json src/entry.sh LICENSE dist/eight-tracks/
chmod 755 dist/eight-tracks/dsp.so dist/eight-tracks/octopus dist/eight-tracks/entry.sh
chmod 644 dist/eight-tracks/module.json dist/eight-tracks/ui.js dist/eight-tracks/help.json dist/eight-tracks/LICENSE

# COPYFILE_DISABLE keeps macOS from adding its own ._ files.
COPYFILE_DISABLE=1 tar -C dist -czf dist/eight-tracks-module.tar.gz eight-tracks
tar -tzvf dist/eight-tracks-module.tar.gz
