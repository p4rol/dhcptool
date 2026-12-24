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
# The 256 MB read limit: a file of exactly 256 MB is read, one byte more is
# refused.  The files are sparse, so they take no disk space.
#
# usage: sh tests/test_size.sh path/to/dhcptool

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/test_size.sh path/to/dhcptool" >&2
	exit 2
fi
bin=$1
tmp=$(mktemp -d "${TMPDIR:-/tmp}/dhcptool-size.XXXXXXXX") || exit 2
trap 'rm -r "$tmp"' EXIT
limit=268435456
fail=0

dd if=/dev/zero of="$tmp/exact" bs=1 count=0 seek=$limit 2>/dev/null
dd if=/dev/zero of="$tmp/over" bs=1 count=0 seek=$((limit + 1)) 2>/dev/null

# Exactly at the limit: read, then reported as text outside a lease.
"$bin" leases -f "$tmp/exact" >/dev/null 2>"$tmp/err"
if grep -q "larger than" "$tmp/err" || ! grep -q "text outside a lease" "$tmp/err"; then
	echo "FAIL a file of exactly 256 MB was not read:" >&2
	cat "$tmp/err" >&2
	fail=1
fi

"$bin" leases -f "$tmp/over" >/dev/null 2>"$tmp/err"
status=$?
if [ $status -ne 1 ] || ! grep -q "over: larger than 256 MB" "$tmp/err"; then
	echo "FAIL a file over 256 MB was not refused (status $status):" >&2
	cat "$tmp/err" >&2
	fail=1
fi

[ $fail -eq 0 ] && echo "test_size: 2 passed"
exit $fail
