#!/bin/bash
# Build the harness from the working core and compare every test ROM's
# per-frame hashes with the golden ones recorded from the original core.
#   check.sh            -> build + compare + benchmark
set -e
cd "$(dirname "$0")/../.."
B="${TMPDIR:-/tmp}/cb"; mkdir -p "$B"
tools/corebench/build.sh core/gambatte "$B/work" >/dev/null
ok=1
for r in pptest.gb ppsound.gb ppsram.gb ppcgbstress.gbc ppfuzz_dmg.gb ppfuzz_cgb.gbc; do
  if "$B/work" hash test/$r 1200 2>/dev/null | cmp -s - tools/corebench/golden/$r.txt; then
    printf "  %-18s identical\n" $r
  else
    printf "  %-18s DIFFERENT (first diff at frame %s)\n" $r \
      "$("$B/work" hash test/$r 1200 2>/dev/null | diff - tools/corebench/golden/$r.txt | head -2 | tail -1 | awk '{print $2}')"
    ok=0
  fi
done
[ $ok = 1 ] && echo "ALL IDENTICAL" || { echo "MISMATCH"; exit 1; }
for r in ppcgbstress.gbc ppsound.gb ppfuzz_cgb.gbc; do
  printf "  %-18s orig %s   now %s\n" $r \
    "$("$B/orig" bench test/$r 6000 2>/dev/null | tail -1 | cut -d' ' -f1)" \
    "$("$B/work" bench test/$r 6000 2>/dev/null | tail -1 | cut -d' ' -f1)"
done
