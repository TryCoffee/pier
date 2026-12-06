#!/bin/bash
# Pier test tool: run one shell line inside a session.sh session and wait until it has finished.
# usage: tools/nested/send.sh RUN_DIR 'line'   e.g. send.sh /tmp/run '$FI m:700,862 w:0.5; shot hover'
H=$(realpath "${1:?run dir}"); shift
printf '%s\n' "$*" > "$H/ctl" && timeout 300 head -n1 "$H/ack"
