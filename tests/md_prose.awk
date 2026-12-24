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
# The prose of a Markdown file for sentence_check.awk: one paragraph per
# line, with each list item a paragraph of its own. Code blocks, tables and
# headings are left out; a link keeps only its text. With "steps", only the
# numbered list items are printed, without their numbers.
#
#	awk -f tests/md_prose.awk README.md
#	awk -v steps=1 -f tests/md_prose.awk README.md

function flush()
{
	if (para != "" && (!steps || step))
		print para
	para = ""
	step = 0
}

/^```/ {
	flush()
	code = !code
	next
}
code { next }
/^[ \t]*$/ || /^#/ || /^\|/ {
	flush()
	next
}
{
	line = $0
	if (line ~ /^[ \t]*[-*][ \t]/) {
		flush()
		sub(/^[ \t]*[-*][ \t]+/, "", line)
	} else if (line ~ /^[ \t]*[0-9]+\.[ \t]/) {
		flush()
		step = 1
		sub(/^[ \t]*[0-9]+\.[ \t]+/, "", line)
	}
	while (match(line, /\[[^]]*\]\([^)]*\)/)) {
		link = substr(line, RSTART, RLENGTH)
		sub(/\]\(.*/, "", link)
		sub(/^\[/, "", link)
		line = substr(line, 1, RSTART - 1) link \
		    substr(line, RSTART + RLENGTH)
	}
	sub(/^[ \t]+/, "", line)
	para = para == "" ? line : para " " line
}
END { flush() }
