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
# Every source file starts with the notice in LICENSE: C sources and
# headers, shell and awk scripts, the fish completions, the manual and
# the Makefile. LICENSE covers the Markdown files, the fuzz dictionaries
# and corpora, and the inputs of the CLI cases.
#
#   sh tests/test_licence.sh [DIRECTORY]
set -u
dir=${1:-.}
fail=0
checked=0

# The text without comment marks, on one line, blanks squeezed.
norm() {
	awk '
	/^#!/ { next }
	{
		sub(/^\.\\" ?/, "")
		sub(/^\/\*$/, "")
		sub(/^ \*\/$/, "")
		sub(/^ \* ?/, "")
		sub(/^ \*$/, "")
		sub(/^# ?/, "")
		printf "%s ", $0
	}' | tr -s ' \t' '  '
}

if [ ! -f "$dir/LICENSE" ]; then
	echo "licence check failed: no LICENSE in $dir" >&2
	exit 1
fi
want=$(norm <"$dir/LICENSE")

list=$(find "$dir" -type f \( -name '*.[ch]' -o -name '*.sh' \
    -o -name '*.awk' -o -name '*.fish' -o -name '*.1' \
    -o -name Makefile \) \
    ! -path '*/.git/*' | sort)
for f in $list; do
	checked=$((checked + 1))
	got=$(head -n 24 "$f" | norm)
	case $got in
	*"$want"*) ;;
	*)	echo "licence check failed: ${f#"$dir"/} does not start" \
		    "with the notice in LICENSE" >&2
		fail=$((fail + 1)) ;;
	esac
done

if [ "$checked" -eq 0 ]; then
	echo "licence check failed: no source files under $dir" >&2
	exit 1
fi
if [ "$fail" -ne 0 ]; then
	echo "licence: $fail of $checked files without the notice" >&2
	exit 1
fi
echo "licence: $checked files carry the notice in LICENSE"
