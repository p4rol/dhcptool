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
# No line of C is longer than 80 columns, with tabs at every 8th column,
# as style(9) asks. Until 0.8.3 tabs were counted as one column, so 200
# lines were over.
set -u
cd "$(dirname "$0")/.." || exit 1
files=$(ls src/*.[ch] tests/*.[ch] fuzz/*.[ch] 2>/dev/null)
awk '
{
	col = 0
	n = length($0)
	for (i = 1; i <= n; i++) {
		if (substr($0, i, 1) == "\t")
			col = col + 8 - col % 8
		else
			col++
	}
	if (col > 80) {
		printf "%s:%d: %d columns\n", FILENAME, FNR, col
		over++
	}
	lines++
}
END {
	if (over) {
		printf "test_style: %d lines over 80 columns\n", over
		exit 1
	}
	printf "test_style: %d lines, none over 80 columns\n", lines
}' $files
