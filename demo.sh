#!/bin/sh
# Builds dsmexec and libdsm, then runs three DSM programs on this machine and checks their results.
# Linux only: the shared area is mapped at a fixed address below 4 GB, which macOS reserves.
set -e
cd "$(dirname "$0")"

make -s -C Phase1 install > /dev/null
make -s -C Phase2 > /dev/null

machines() { for i in $(seq "$1"); do echo localhost; done > "/tmp/dsm_machines_$1"; echo "/tmp/dsm_machines_$1"; }
run() { n=$1; shift; echo "\$ dsmexec <$n x localhost> $*" >&2; timeout 60 ./Phase1/bin/dsmexec "$(machines "$n")" "$@" | grep -F '[Proc# ' | grep -v Finalizing; }

out=$(run 4 ./Phase1/bin/all_touch); echo "$out"
echo "$out" | grep -q "New value is 0000001111"

out=$(run 2 ./Phase1/bin/double_touch); echo "$out"
echo "$out" | grep -q "\[Proc 1\] integer value: 12"

out=$(run 8 ./Phase1/bin/contention); echo "$out"
[ "$(echo "$out" | grep -c "sum = 36")" -eq 8 ]

echo "All checks passed."
