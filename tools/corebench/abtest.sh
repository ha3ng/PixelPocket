#!/bin/bash
# Interleaved A/B timing (robust against background load): abtest.sh <binA> <binB> <rom> [rounds]
A="$1"; B="$2"; R="$3"; N="${4:-5}"
ta=(); tb=()
for i in $(seq 1 $N); do
  ta+=("$("$A" bench "$R" 4000 2>/dev/null | tail -1 | cut -d' ' -f1)")
  tb+=("$("$B" bench "$R" 4000 2>/dev/null | tail -1 | cut -d' ' -f1)")
done
python3 -c "
import sys,statistics as s
a=[float(x) for x in sys.argv[1].split()]; b=[float(x) for x in sys.argv[2].split()]
ma,mb=s.median(a),s.median(b)
print('%-18s A %.4f  B %.4f  ms/frame (median of %d)  B/A = %.2f' % (sys.argv[3], ma, mb, len(a), mb/ma))
" "${ta[*]}" "${tb[*]}" "$(basename "$R")"
