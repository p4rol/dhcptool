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
# The prose of a rendered manual for sentence_check.awk: one paragraph per
# line, from DESCRIPTION on, without SYNOPSIS, FILES and SEE ALSO. Give it
# the output of "mandoc -T ascii | col -bx" on a page whose literal displays
# (.Bd -literal, .Dl) are taken out first. A list item is a paragraph of
# its own, without its bullet or number, and so is the head of a tagged
# item that stands on a line of its own, such as a command's synopsis.
#
#	sed '/^\.Bd -literal/,/^\.Ed/d; /^\.Dl /d' page.1 |
#	    mandoc -T ascii | col -bx | awk -f tests/man_prose.awk

function flush()
{
	if (para != "")
		print para
	para = ""
	lines = 0
}

function indent(s)
{
	match(s, /^ */)
	return RLENGTH
}

NR == 1 || /^OpenBSD / { next }		# the page's header and footer
/^[A-Z][A-Z ]*$/ {			# a section
	flush()
	on = $0 != "NAME" && $0 != "SYNOPSIS" && $0 != "FILES" &&
	    $0 != "SEE ALSO"
	next
}
!on { next }
/^[ \t]*$/ {
	flush()
	next
}
{
	line = $0
	if (line ~ /^ *(o|[0-9]+\.) /)
		flush()
	else if (lines == 1 && indent(line) > first_indent &&
	    first !~ /[^ ]  +[^ ]/)
		flush()			# a head alone on its line
	if (lines == 0) {
		first = line
		first_indent = indent(line)
	}
	lines++
	sub(/^ *(o|[0-9]+\.) +/, "", line)
	sub(/^ +/, "", line)
	para = para == "" ? line : para " " line
}
END { flush() }
