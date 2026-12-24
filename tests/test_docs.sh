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
# The README, the manual and the documents in docs/ against the code and
# the rules of docs/writing.md: sentence lengths, retired words, the table
# of commands, named files, links and spelling.
set -eu
prog=dhcptool
man=dhcptool.1
docs="README.md docs/*.md"
man_words=2300
fail=0
problem() { printf 'documentation check failed: %s\n' "$*" >&2; fail=1; }

# Sentences of at most 25 words; steps of one sentence of at most 20.
long=$(awk -f tests/md_prose.awk README.md |
    awk -v limit=25 -v name=README.md -f tests/sentence_check.awk)
[ -z "$long" ] || problem "$long"
long=$(awk -v steps=1 -f tests/md_prose.awk README.md |
    awk -v limit=20 -v most=1 -v name="README.md step" -f tests/sentence_check.awk)
[ -z "$long" ] || problem "$long"
[ "$(awk -f tests/md_prose.awk README.md | grep -c .)" -ge 10 ] ||
    problem "too little prose read from README.md"

# The manual as people read it. Until 0.8.4 these checks read its source a
# line at a time, and missed "host declarations" split over two lines:
# man_text is the whole rendered page on one line, man_prose its prose
# (tests/man_prose.awk), one paragraph per line.
if command -v mandoc >/dev/null 2>&1; then
	man_text=$(mandoc -T ascii "$man" | col -bx | tr -s ' \t\n' '   ')
	man_prose=$(sed '/^\.Bd -literal/,/^\.Ed/d; /^\.Dl /d' "$man" |
	    mandoc -T ascii | col -bx | awk -f tests/man_prose.awk)
	[ "$(printf '%s\n' "$man_prose" | grep -c .)" -ge 20 ] ||
	    problem "too little prose read from $man"
	long=$(printf '%s\n' "$man_prose" |
	    awk -v limit=25 -v name="$man" -f tests/sentence_check.awk)
	[ -z "$long" ] || problem "$long"
	words=$(printf '%s\n' "$man_prose" | wc -w | tr -d ' ')
	[ "$words" -le "$man_words" ] ||
	    problem "$man has $words words of prose, more than $man_words"
else
	echo "test_docs: no mandoc, so the manual is checked as written"
	man_text=$(cat "$man")
	words=unchecked
fi

# Every command is in the README's table of commands. Until 0.8.1 the
# README's first sentence left out check.
commands=$(sed -n 's/^[[:space:]]*{ "\([a-z]*\)",.*/\1/p' "src/$prog.c")
[ "$(printf '%s\n' "$commands" | grep -c .)" -ge 5 ] ||
    problem "commands not read from src/$prog.c: $commands"
for command in $commands; do
	grep -qE "^\| \`$command[\` ]" README.md ||
	    problem "$command is not in the README's table of commands"
done

# Named files exist, but for the sources of dhcpd the readers follow.
for name in $(grep -ohE '`[A-Za-z0-9_./-]+\.(c|h|sh|awk|md|fish)`' $docs | tr -d '`' | sort -u); do
	case $name in conflex.c | confpars.c | usr.sbin/dhcpd/*) continue ;; esac
	[ -e "$name" ] || [ -e "src/$name" ] || [ -e "tests/$name" ] ||
	    [ -e "docs/$name" ] ||
	    problem "$name is named but does not exist"
done

# Links resolve, from the document that holds them.
for file in $docs; do
	for link in $(grep -oE '\]\([^)#]+' "$file" | sed 's/^](//' | grep -v '^https\{0,1\}:' || true); do
		[ -e "$(dirname "$file")/$link" ] || problem "$file links to $link"
	done
done

# UK spelling, but for names that cannot change.
american='rganiz|ecogniz|ynchroniz|ehavior|olor|nalyzer|nitializ|ormaliz'
if grep -nE "$american" README.md "$prog.fish" >&2 ||
    printf '%s\n' "$man_text" | grep -oE "[^ ]*($american)[^ ]*" >&2; then
	problem "the README, the manual or $prog.fish uses an American spelling"
fi

# Retired words (docs/writing.md) stay out of what people read: the code's
# string literals, the descriptions of the fish completions, the manual and
# the README.
retired=$(awk '/^## Retired words/ { on = 1; next } /^## / { on = 0 }
    on && /^\| `/ { sub(/^\| `/, ""); sub(/`.*/, ""); print }' docs/writing.md)
[ "$(printf '%s\n' "$retired" | grep -c .)" -ge 2 ] ||
    problem "retired words not read from writing.md: $retired"
set --
while IFS= read -r retired_word; do
	[ -n "$retired_word" ] && set -- "$@" -e "$retired_word"
done <<EOF
$retired
EOF
found=$( { grep -noE '"([^"\\]|\\.)*"' src/*.c;
    grep -HnoE -e "-d '[^']*'" "$prog.fish"; grep -n '' README.md; } |
    grep -iF "$@" || true)
found=$found$(printf '%s\n' "$man_text" | grep -oiF "$@" | sed "s|^|$man: |" ||
    true)
[ -z "$found" ] || problem "retired words (docs/writing.md): $found"

# The limits writing.md gives are the limits this test uses.
for limit in 20 25; do
	grep -qF "limit=$limit " tests/test_docs.sh ||
	    problem "test_docs.sh does not check the limit of $limit words"
	grep -qF "at most $limit words" docs/writing.md ||
	    problem "writing.md does not give the limit of $limit words"
done
grep -qF "at most $man_words words" docs/writing.md ||
    problem "writing.md does not give the manual's limit of $man_words words"

[ "$fail" = 0 ] || exit 1
echo "documentation checks passed: sentences, the manual's $words words, $(printf '%s\n' "$commands" | grep -c .) commands, files, links, spelling, retired words, limits"
