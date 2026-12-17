#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
#
# Capture a run on the board's USB-UART: start reading, run the programming
# command (the program starts as soon as the FPGA is configured), then keep
# reading until the run's last line ("rocket-pqc: run end, exit <n>", printed
# by every configuration) or until <timeout> seconds have passed.
#
# Usage: uart_capture.sh <tty> <log> <timeout_s> <program command ...>
# Exit status: 0 when the end line came, 1 otherwise (timeout, programming).

tty=$1 log=$2 timeout=$3
shift 3

stty -F "$tty" 115200 raw -echo || exit 1
: > "$log"
cat "$tty" > "$log" &
cat_pid=$!
trap 'kill $cat_pid 2>/dev/null' EXIT

if ! "$@"; then
	echo "uart_capture: programming failed" >&2
	exit 1
fi

i=0
while [ "$i" -lt "$timeout" ]; do
	if grep -q "rocket-pqc: run end, exit" "$log"; then
		sleep 1 # the rest of the line
		exit 0
	fi
	sleep 1
	i=$((i + 1))
done
echo "uart_capture: no end line after ${timeout} s" >&2
exit 1
