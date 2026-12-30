#!/bin/sh
# Runs all tests on the computer, side by side. Run build.sh first. No Move is needed.
cd "$(dirname "$0")/.." || exit 1

octopus() { "${CC:-cc}" -O2 tests/octopus_test.c -o build/octopus_test && ./build/octopus_test; }
entry() { python3 tests/entry_test.py; }
ui() { node tests/ui_test.mjs; }
package() { python3 -m unittest discover tests; }

octopus > build/octopus.log 2>&1 & a=$!
entry > build/entry.log 2>&1 & b=$!
package > build/package.log 2>&1 & c=$!
ui > build/ui.log 2>&1 & d=$!
failed=0
wait $a || failed=1
wait $b || failed=1
wait $c || failed=1
wait $d || failed=1
cat build/octopus.log build/entry.log build/ui.log build/package.log
[ $failed = 0 ] && echo "All tests passed" || echo "SOME TESTS FAILED"
exit $failed
