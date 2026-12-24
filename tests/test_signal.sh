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
# A Ctrl-C while dhcptool changes the file takes effect only once the file
# is whole: the new one in place with its backup, or the old one back.
# tests/dhcptool-signal runs tests/sigparent in place of dhcpd and rcctl,
# and takes tests/signal-work/dhcpd.conf for the file dhcpd reads; sigparent
# sends SIGINT to dhcptool while it waits for them. Until 0.8.2 dhcptool
# stopped there, leaving its temporary file, or the new file after a
# failed restart.
set -u
prog=./tests/dhcptool-signal
work=tests/signal-work
conf=$work/dhcpd.conf
fail=0
problem() { printf 'test_signal: %s\n' "$*" >&2; fail=1; }

rm -rf "$work"
mkdir "$work"
trap 'rm -rf "$work"' EXIT
: >"$work/dhcpd.leases"

cat >"$work/untidy.conf" <<'EOF'
subnet 192.168.1.0 netmask 255.255.255.0 {
	range 192.168.1.100 192.168.1.200;
		host one {
			hardware ethernet 00:11:22:33:44:01;
			fixed-address 192.168.1.10;
		}
	host two {
		hardware ethernet 00:11:22:33:44:02;
		fixed-address 192.168.1.11;
	}
}
EOF

# SIGINT while "dhcpd -n" tests the new file: the save goes on to the end.
cp "$work/untidy.conf" "$conf"
"$prog" tidy -y -f "$conf" >"$work/out" 2>&1
status=$?
[ "$status" -ne 0 ] || problem "tidy: not stopped by SIGINT after saving"
cmp -s "$conf" "$work/untidy.conf" && problem "tidy: the file was not saved"
[ "$(ls "$work" | grep -c '^dhcpd\.conf\..*\.bak$')" = 1 ] ||
    problem "tidy: no backup"
ls -a "$work" | grep -q '^\.dhcptool\.' && problem "tidy: temporary file left"
rm -f "$work"/dhcpd.conf.*.bak

# SIGINT while rcctl restarts dhcpd, which fails: the old file goes back.
cp "$work/untidy.conf" "$conf"
printf 'y\n' | "$prog" remove -y -D -f "$conf" -l "$work/dhcpd.leases" two \
    >"$work/out" 2>&1
cmp -s "$conf" "$work/untidy.conf" ||
    problem "remove: the old file is not back after the failed restart"
grep -q 'is back as it was' "$work/out" ||
    problem "remove: did not say the old file is back"
ls -a "$work" | grep -q '^\.dhcptool\.' && problem "remove: temporary file left"

if [ "$fail" != 0 ]; then
	cat "$work/out" >&2
	exit 1
fi
echo "test_signal: 2 passed"
