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
# Run dhcptool for each case in tests/cli/cases/NAME, in a copy of the
# case directory so that commands that change a file change only the copy:
#   args             the arguments
#   input.*          the files the case reads (and may change)
#   stdin            standard input, if the case answers questions;
#                    otherwise standard input is /dev/null
#   expected.out     standard output
#   expected.err     standard error
#   expected.status  exit status
#   expected.conf    if present: input.conf as the command leaves it.  When
#                    it changed, exactly one backup input.conf.*.bak must
#                    hold the original; when it did not, there must be none.
# A backup's date and time in the output is shown as DATE.
#
# usage: sh tests/run_cli.sh path/to/dhcptool
# With UPDATE=1 the expected files are rewritten from the actual results;
# review the diff before committing it.

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/run_cli.sh path/to/dhcptool" >&2
	exit 2
fi
bin=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
cases=$(cd "$(dirname "$0")" && pwd)/cli/cases
tmp=$(mktemp -d "${TMPDIR:-/tmp}/dhcptool-cli.XXXXXXXX") || exit 2
trap 'rm -r "$tmp"' EXIT

# Backup names hold the time they were made.
undate() {
	sed -E 's/\.[0-9]{4}-[0-9]{2}-[0-9]{2}-[0-9]{6}(-[0-9])?\.bak/.DATE.bak/g'
}

pass=0
fail=0
for dir in "$cases"/*/; do
	dir=${dir%/}
	name=$(basename "$dir")
	work="$tmp/work"
	rm -rf "$work"
	mkdir "$work"
	for f in "$dir"/input.*; do
		[ -e "$f" ] && cp "$f" "$work/"
	done
	input=/dev/null
	[ -f "$dir/stdin" ] && input="$dir/stdin"
	args=$(cat "$dir/args")
	(cd "$work" && eval "\"\$bin\" $args") <"$input" >"$tmp/out.raw" \
	    2>"$tmp/err.raw"
	echo $? >"$tmp/status"
	undate <"$tmp/out.raw" >"$tmp/out"
	undate <"$tmp/err.raw" >"$tmp/err"

	ok=1
	problems=""
	if [ -f "$dir/expected.conf" ]; then
		set -- "$work"/input.conf.*.bak
		[ -e "$1" ] || set --
		if cmp -s "$work/input.conf" "$dir/input.conf"; then
			[ $# -eq 0 ] || problems="a backup was made but the file did not change"
		elif [ $# -ne 1 ]; then
			problems="the file changed with $# backups, not 1"
		elif ! cmp -s "$1" "$dir/input.conf"; then
			problems="the backup is not the original file"
		fi
	fi
	set -- "$work"/.dhcptool.*
	[ -e "$1" ] && problems="${problems:+$problems; }a temporary file was left"

	if [ "${UPDATE:-0}" = 1 ]; then
		cp "$tmp/out" "$dir/expected.out"
		cp "$tmp/err" "$dir/expected.err"
		cp "$tmp/status" "$dir/expected.status"
		[ -f "$dir/expected.conf" ] && cp "$work/input.conf" "$dir/expected.conf"
		[ -n "$problems" ] && echo "WARNING $name: $problems" >&2
		continue
	fi
	for f in out err status; do
		if ! cmp -s "$tmp/$f" "$dir/expected.$f"; then
			ok=0
			echo "FAIL $name: $f differs" >&2
			diff -u "$dir/expected.$f" "$tmp/$f" >&2
		fi
	done
	if [ -f "$dir/expected.conf" ] &&
	    ! cmp -s "$work/input.conf" "$dir/expected.conf"; then
		ok=0
		echo "FAIL $name: input.conf differs" >&2
		diff -u "$dir/expected.conf" "$work/input.conf" >&2
	fi
	if [ -n "$problems" ]; then
		ok=0
		echo "FAIL $name: $problems" >&2
	fi
	if [ $ok = 1 ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
	fi
done

[ "${UPDATE:-0}" = 1 ] && { echo "run_cli: expected files rewritten"; exit 0; }
echo "run_cli: $pass passed, $fail failed"
[ $fail -eq 0 ]
