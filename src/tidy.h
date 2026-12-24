/*
 * Copyright (c) 2024-2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * tidy.h: indent dhcpd.conf evenly.
 *
 * Each line is indented by how deep it is in "{ }" blocks, one unit a
 * level, where the unit is the indentation most lines one level deep
 * already have (a tab if none do).  A line that starts with "}" is one
 * level out.  Blanks at the ends of lines go.  Nothing else changes: not
 * the order, not blank lines, not the text of any line, and not a line in
 * or after a line break inside a quoted string.
 */
#ifndef TIDY_H
#define TIDY_H

#include <stddef.h>

#define TIDY_WHAT_LEN	96

struct tidy_change {
	size_t	first;		/* lines first..last changed the same way */
	size_t	last;
	char	what[TIDY_WHAT_LEN];
};

struct tidy {
	char			*text;		/* the tidied text */
	size_t			 len;
	char			 unit[16];	/* "\t" or spaces */
	char			 unit_desc[16];	/* "a tab", "8 spaces" */
	struct tidy_change	*change;
	size_t			 nchange;
	size_t			 change_cap;
	size_t			 nlines;	/* lines that change */
};

/* Returns 0, or -1 with errno set if memory runs out.  t must be zeroed. */
int	tidy_run(const char *buf, size_t len, struct tidy *t);
void	tidy_free(struct tidy *t);

/*
 * Do a and b have the same lines, apart from blanks at their two ends?
 * The check tidy's caller makes before saving.
 */
int	tidy_same_lines(const char *a, size_t alen, const char *b,
	    size_t blen);

#endif
