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
# dhcptool add tests the new file with "dhcpd -n" where dhcpd is installed:
# a file that dhcptool reads but dhcpd refuses must not be installed.
# 0.5.0 before release: under unveil(2) access(2) said dhcpd was missing,
# so the test was skipped and such a file was installed.
#
# usage: sh tests/test_dhcpd.sh path/to/dhcptool
# Skipped where /usr/sbin/dhcpd is not installed.

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/test_dhcpd.sh path/to/dhcptool" >&2
	exit 2
fi
if [ ! -x /usr/sbin/dhcpd ]; then
	echo "test_dhcpd: skipped, no /usr/sbin/dhcpd here"
	exit 0
fi
bin=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d "${TMPDIR:-/tmp}/dhcptool-dhcpd.XXXXXXXX") || exit 2
trap 'rm -r "$tmp"' EXIT
fail=0

# dhcptool skips statements it does not know; dhcpd refuses this one.
cat > "$tmp/bad.conf" <<'EOF'
subnet 10.0.0.0 netmask 255.255.255.0 {
	not-a-dhcpd-statement 1;
	range 10.0.0.100 10.0.0.200;
}
EOF
cat > "$tmp/good.conf" <<'EOF'
subnet 10.0.0.0 netmask 255.255.255.0 {
	range 10.0.0.100 10.0.0.200;
}
EOF
: > "$tmp/leases"
cp "$tmp/bad.conf" "$tmp/bad.orig"
cp "$tmp/good.conf" "$tmp/good.orig"

"$bin" add -y -m 02:00:00:00:00:01 -n a -f "$tmp/bad.conf" \
    -l "$tmp/leases" </dev/null >"$tmp/out" 2>&1
status=$?
if [ $status -ne 1 ] || ! cmp -s "$tmp/bad.conf" "$tmp/bad.orig" ||
    ! grep -q "dhcpd -n refused the new file" "$tmp/out"; then
	echo "FAIL a file dhcpd -n refuses was installed (status $status):" >&2
	cat "$tmp/out" >&2
	fail=1
fi

"$bin" add -y -m 02:00:00:00:00:01 -n a -f "$tmp/good.conf" \
    -l "$tmp/leases" </dev/null >"$tmp/out" 2>&1
status=$?
if [ $status -ne 0 ] || cmp -s "$tmp/good.conf" "$tmp/good.orig" ||
    grep -q "not tested" "$tmp/out" ||
    ! /usr/sbin/dhcpd -n -c "$tmp/good.conf"; then
	echo "FAIL a file dhcpd -n accepts was not installed (status $status):" >&2
	cat "$tmp/out" >&2
	fail=1
fi

set -- "$tmp"/.dhcptool.*
if [ -e "$1" ]; then
	echo "FAIL temporary files were left: $*" >&2
	fail=1
fi

[ $fail -eq 0 ] && echo "test_dhcpd: 2 passed"
exit $fail
