#!/bin/bash
# Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
# SPDX-License-Identifier: Apache-2.0
# Test the sub-GHz phy, channel and modem with bare devices: test/run_tests.sh <output path>
# <output path> is that given to build.sh
set -u
out=$(realpath "${1:?Usage: $0 <output path>}")
cd "$out/bin" || exit 1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failures=0

# EU channels (5005 Table 3.1), as the devices tune to them: R1 is 20 kHz up (G.9959 Table 7-4)
R1=868420000
R2=868400000
R3=869850000
# The first one of EU Long Range (5005 Table 4.1)
LR1=864000000
ALL="R3:$R3 R2:$R2 R1:$R1 LR1:$LR1"
MS=1000
S=1000000

# simulate <name> <phy options> <script of device 0> <script of device 1>...
# Output: $tmp/<name>.<device>. The phy must exit with $phy_exit
phy_exit=0
simulate() {
  local name=$1 phy_opts=$2 n=0 pids=()
  shift 2
  for script; do
    echo "$script" > "$tmp/script.$n"
    ./bs_device_SubG_script -s="subg_$name" -d=$n -no-color -script="$tmp/script.$n" \
      > "$tmp/$name.$n" 2>&1 &
    pids+=($!)
    n=$((n + 1))
  done
  # shellcheck disable=SC2086 # It is several options
  timeout 60 ./bs_SubG_phy_v1 -s="subg_$name" -D=$n -no-color -sim_length=$((100 * S)) \
       $phy_opts > "$tmp/$name.phy" 2>&1
  if [ $? != $phy_exit ]; then
    echo "FAIL: exit code of the phy:"; cat "$tmp/$name.phy"
    failures=$((failures + 1))
    kill "${pids[@]}" 2>/dev/null
  fi
  wait "${pids[@]}"
}

# expect <what> <count: number or min-max> <pattern> <name>.<device>
expect() {
  local n min=${2%-*} max=${2#*-}
  n=$(grep -c -- "$3" "$tmp/$4")
  if [ "$n" -ge "$min" ] && [ "$n" -le "$max" ]; then
    echo "PASS: $1 ($n)"
  else
    echo "FAIL: $1: $n times '$3', instead of $2, in:"
    tail -20 "$tmp/$4"
    failures=$((failures + 1))
  fi
}

psdu=0102030401410a0d0255aa

for r in R1 R2 R3 LR1; do
  simulate exchange_$r "" "$((10 * MS)) TX $r ${!r} 0 $psdu
$((100 * MS)) RX $((100 * MS)) $ALL" "0 RX $((90 * MS)) $ALL
$((110 * MS)) TX $r ${!r} 0 ${psdu}01"
  expect "$r frame received while hopping" 1 "RX FRAME $r .* ${psdu}$" exchange_$r.1
  expect "$r frame received in the other direction" 1 "RX FRAME $r .* ${psdu}01$" exchange_$r.0
done

big=$(printf 'a5%.0s' $(seq 168))
simulate biggest "" "$((10 * MS)) TX R3 $R3 0 $big" "0 RX $((90 * MS)) $ALL"
expect "R3 frame of 170 bytes" 1 "RX FRAME R3 .* $big$" biggest.1

cat > "$tmp/cut" <<X
0 1 : 200
1 0 : 200
X
simulate cut "-argschannel -file=$tmp/cut" "$((10 * MS)) TX R3 $R3 0 $psdu" \
  "0 RX $((90 * MS)) $ALL" "0 RX $((90 * MS)) $ALL"
expect "frame lost in a cut link" 0 "RX [FBE]" cut.1
expect "frame received by another device meanwhile" 1 "RX FRAME" cut.2

# The interferer starts after the sync word. LR1 spreads its signal: a stronger one is needed
for r in R1 R2 R3 LR1; do
  simulate interferer_$r "" "$((10 * MS)) TX $r ${!r} 0 $psdu" "0 RX $((90 * MS)) $ALL" \
    "$((11 * MS)) CW ${!r} $([ $r = LR1 ] && echo 10 || echo 0) $((30 * MS))"
  expect "$r frame corrupted by an interferer" 0 "RX FRAME" interferer_$r.1
done
simulate spread "" "$((10 * MS)) TX LR1 $LR1 0 $psdu" "0 RX $((90 * MS)) $ALL" \
  "$((11 * MS)) CW $LR1 0 $((30 * MS))"
expect "LR1 frame that withstands an interferer as strong as it" 1 "RX FRAME LR1" spread.1
simulate collision "" "$((10 * MS)) TX R3 $R3 0 $big" "0 RX $((90 * MS)) $ALL" \
  "$((15 * MS)) TX R3 $R3 0 $big"
expect "frame corrupted by another one" 1 "RX ERROR R3" collision.1
expect "no frame received in a collision" 0 "RX FRAME" collision.1
simulate other_channel "" "$((10 * MS)) TX R3 $R3 0 $big" "0 RX $((90 * MS)) $ALL" \
  "$((15 * MS)) TX R2 $R2 0 $psdu"
expect "frame not affected by one in another channel" 1 "RX FRAME R3 .* $big" other_channel.1

simulate cca "" "$((10 * MS)) TX R2 $R2 0 $big" "$((20 * MS)) CCA R2 $R2 -80 $MS
$((22 * MS)) CCA R3 $R3 -80 $MS
$((90 * MS)) CCA R2 $R2 -80 $MS"
expect "CCA of a busy channel" 1 "^d_01: @00:00:00.021.*CCA busy" cca.1
expect "CCA of another channel, and once it is over" 2 "CCA free" cca.1

# A sleeping receiver wakes up for a moment every 100 ms (G.9959 clauses 8.1.3.10 to 8.1.3.12)
checks=$(for i in $(seq 1 9); do echo "$((i * 100123)) RX 4900 R2:$R2"; done)
simulate beam "" "$((250 * MS)) BEAM R2 $R2 0 2 171 $((300 * MS))" "$checks"
expect "R2 beam found in the brief checks during it" 6 "RX BEAM R2 .* 5502ab" beam.1
expect "brief checks without beam" 6 "RX end" beam.1

# Long Range: the node ID is of 12 bits
simulate beam_lr "" "$((10 * MS)) BEAM LR1 $LR1 0 258 171 $((100 * MS))" "$((50 * MS)) RX 2000 LR1:$LR1"
expect "LR1 beam found in a brief check" 1-3 "RX BEAM LR1 .* 550102ab" beam_lr.1
simulate no_beam "" "$((250 * MS)) TX R2 $R2 0 $psdu" "$checks"
expect "no beam found when there is none" 0 "RX BEAM" no_beam.1

# Sensitivity: less than 1% lost at the level of G.9959 Table 7-8, everything far below it.
# The frames start at different moments of the receiver's hopping.
fer() {
  local r=$1 n=300 script=""
  for i in $(seq $n); do script+="$((i * 50 * MS + i * 17)) TX $r ${!r} 0 $psdu"$'\n'; done
  simulate "fer_$r$2" "-nodump -argschannel -at=100 -atextra=$(($2 - 100))" "$script" \
    "0 RX $((17 * S)) $ALL"
  expect "$r frames received at -$2 dBm" "$3" "RX FRAME" "fer_$r$2.1"
}
fer R1 95 298-300
fer R2 92 298-300
fer R3 89 298-300
fer R1 120 0-3
fer R2 118 0-3
fer R3 115 0-3
fer LR1 102 298-300
fer LR1 113 0-3

# Determinism: dump a marginal link, then compare two more runs to it
marginal=$(for i in $(seq 50); do echo "$((i * 50 * MS)) TX R3 $R3 0 $big"; done)
run_marginal() {
  simulate marginal "-rs=$1 $2 -argschannel -at=100 -atextra=2" "$marginal" "0 RX $((3 * S)) $ALL"
}
run_marginal 7 ""
cp "$tmp/marginal.1" "$tmp/first"
expect "a marginal link loses some frames" 1-49 "RX FRAME" marginal.1
run_marginal 7 "-c"
if cmp "$tmp/first" "$tmp/marginal.1"; then
  echo "PASS: the same seed gives the same result"
else
  echo "FAIL: the same seed gave another result"
  failures=$((failures + 1))
fi
phy_exit=1
run_marginal 8 "-c"
phy_exit=0
expect "differences found by the compare mode" 1-9 "Check: Device" marginal.phy
if cmp -s "$tmp/first" "$tmp/marginal.1"; then
  echo "FAIL: another seed gave the same result"
  failures=$((failures + 1))
else
  echo "PASS: another seed gives another result"
fi

[ $failures = 0 ] && echo "All tests passed" || echo "$failures failures"
exit $((failures > 0))
