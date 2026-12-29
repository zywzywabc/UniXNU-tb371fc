#!/bin/bash
# Run a tb371fc kernel round and retry when the compositor never came up (the flaky
# SpringBoard stall: swaps stay in single digits, gestures deliver but nothing draws).
set -u
attempts=${ATTEMPTS:-3}
min_swaps=${MIN_SWAPS:-30}
shift_args="$*"
for attempt in $(seq 1 "$attempts"); do
  echo "=== attempt $attempt/$attempts ==="
  cd /opt/unixnu || exit 1
  before=$(ls -1t out/tb371fc/device-logs | head -1)
  caffeinate -d env TB371FC_GPU_USERSPACE=/opt/unixnu/out/tb371fc/gpu-metal \
    bash -c "cd ../UniXNU-tb371fc && scripts/kernel-round.sh $shift_args" 2>&1 | tail -4
  after=$(ls -1t out/tb371fc/device-logs | head -1)
  [ "$after" = "$before" ] && { echo "no new log dir"; continue; }
  swaps=$(tr -d '\000' < "out/tb371fc/device-logs/$after/pstore/console-ramoops-0" 2>/dev/null |
    grep -a "display: stage 10" | tail -1 | sed -E 's/.*swaps ([0-9]+).*/\1/')
  swaps=${swaps:-0}
  echo "log=$after swaps=$swaps (need >= $min_swaps)"
  if [ "$swaps" -ge "$min_swaps" ]; then echo "OK: compositor came up"; exit 0; fi
done
echo "GAVE UP: compositor never came up in $attempts attempts"
exit 1
