#!/bin/sh
#
# Copyright (c) 2024-2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# dhcptool add, for a subnet the file gives no NTP servers: the default is
# this machine's own address there, and that address is never given to
# the new host.  With NTP servers in the subnet, no per-host ones are added.
#
# usage: sh tests/test_local_ntp.sh path/to/dhcptool
# Skipped where ifconfig shows no IPv4 address but loopback ones.

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/test_local_ntp.sh path/to/dhcptool" >&2
	exit 2
fi
addr=$(ifconfig 2>/dev/null |
    awk '$1 == "inet" && $2 !~ /^127\./ { print $2; exit }')
case $addr in
[0-9]*.[0-9]*.[0-9]*.[0-9]*) ;;
*)	echo "test_local_ntp: skipped, no IPv4 address here"
	exit 0 ;;
esac
bin=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d "${TMPDIR:-/tmp}/dhcptool-ntp.XXXXXXXX") || exit 2
trap 'rm -r "$tmp"' EXIT
net=${addr%.*}
fail=0

printf 'subnet %s.0 netmask 255.255.255.0 {\n}\n' "$net" > "$tmp/plain.conf"
printf 'subnet %s.0 netmask 255.255.255.0 {\n\toption ntp-servers %s;\n}\n' \
    "$net" "$addr" > "$tmp/ntp.conf"
: > "$tmp/leases"

"$bin" add -D -y -m 02:00:00:00:00:77 -n ntp-test -f "$tmp/plain.conf" \
    -l "$tmp/leases" </dev/null >"$tmp/out" 2>&1
if ! grep -q "option ntp-servers $addr;" "$tmp/plain.conf" ||
    grep -q "fixed-address $addr;" "$tmp/plain.conf" ||
    ! grep -q "This machine is $addr there" "$tmp/out"; then
	echo "FAIL this machine ($addr) was not the NTP default:" >&2
	cat "$tmp/out" "$tmp/plain.conf" >&2
	fail=1
fi

"$bin" add -D -y -m 02:00:00:00:00:78 -n ntp-test -f "$tmp/ntp.conf" \
    -l "$tmp/leases" </dev/null >"$tmp/out" 2>&1
if [ "$(grep -c 'ntp-servers' "$tmp/ntp.conf")" -ne 1 ]; then
	echo "FAIL NTP servers were added though the subnet gives them:" >&2
	cat "$tmp/out" "$tmp/ntp.conf" >&2
	fail=1
fi

[ $fail -eq 0 ] && echo "test_local_ntp: 2 passed"
exit $fail
