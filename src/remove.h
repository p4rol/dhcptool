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
 * remove.h: find a host and take its block out of dhcpd.conf.
 *
 * The block goes with any comment lines directly above it (no blank line
 * between) and anything after its "}" on the same line that is only a
 * comment.  Where that leaves two blank lines together, one goes too.
 * Nothing else in the text changes.
 */
#ifndef REMOVE_H
#define REMOVE_H

#include <stddef.h>

#include "conf.h"

/* What goes: len bytes at off, lines first..last of the old text. */
struct remove_span {
	size_t	off;
	size_t	len;
	size_t	first_line;
	size_t	last_line;
	size_t	comment_lines;	/* comment lines above the block, in it */
};

/*
 * The hosts that answer to query: a host name (ignoring case), a MAC
 * address, or a fixed IP address.  At most max go to out, in file order;
 * returns how many match.
 */
size_t	remove_match(const struct conf_list *c, const char *query,
	    const struct conf_host **out, size_t max);

void	remove_span(const char *buf, size_t len, const struct conf_host *h,
	    struct remove_span *sp);

/* The text without the span; malloc'd, its length in *outlen. */
char	*remove_apply(const char *buf, size_t len, const struct remove_span *sp,
	    size_t *outlen);

#endif
