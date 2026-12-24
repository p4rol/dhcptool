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
 * remove.c: find a host and take its block out of dhcpd.conf.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"
#include "remove.h"

static int
lower(int ch)
{
	return ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch;
}

static int
casecmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		int x = lower((unsigned char)*a), y = lower((unsigned char)*b);

		if (x != y)
			return x < y ? -1 : 1;
		if (x == 0)
			return 0;
	}
}

static int
is_blank(int ch)
{
	return ch == ' ' || ch == '\t' || ch == '\r';
}

size_t
remove_match(const struct conf_list *c, const char *query,
    const struct conf_host **out, size_t max)
{
	char buf[64];
	uint8_t hw[LEASE_HW_MAX];
	uint32_t ip;
	size_t i, j, n = 0, hwlen = 0, qlen = strlen(query);
	int is_ip, is_mac = 0;

	is_ip = lease_parse_ip(query, qlen, &ip) == 0;
	if (!is_ip && qlen < sizeof(buf)) {
		for (i = 0; i <= qlen; i++)
			buf[i] = query[i] == '-' ? ':' : query[i];
		is_mac = lease_parse_hex(buf, qlen, hw, LEASE_HW_MAX,
		    &hwlen) == 0 && hwlen == 6 && strchr(buf, ':') != NULL;
	}
	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];
		int hit = casecmp(h->name, query) == 0;

		if (is_mac && h->hw_len == hwlen &&
		    memcmp(h->hw, hw, hwlen) == 0)
			hit = 1;
		for (j = 0; is_ip && j < h->naddr; j++)
			if (h->addr[j].name[0] == '\0' && h->addr[j].ip == ip)
				hit = 1;
		if (hit) {
			if (n < max)
				out[n] = h;
			n++;
		}
	}
	return n;
}

static size_t
line_start(const char *buf, size_t off)
{
	while (off > 0 && buf[off - 1] != '\n')
		off--;
	return off;
}

/* The line at off (a line start) holds only blanks. */
static int
blank_line(const char *buf, size_t len, size_t off)
{
	for (; off < len && buf[off] != '\n'; off++)
		if (!is_blank((unsigned char)buf[off]))
			return 0;
	return 1;
}

/*
 * Is off (a line start) inside a quoted string?  Scans from the start as
 * dhcpd's lexer does: '#' starts a comment outside a string, and a string
 * runs to the next '"', a backslash taking the byte after it except '"'.
 */
static int
in_string_at(const char *buf, size_t off)
{
	size_t i;
	int in_string = 0, in_comment = 0;

	for (i = 0; i < off; i++) {
		char ch = buf[i];

		if (in_comment) {
			if (ch == '\n')
				in_comment = 0;
		} else if (in_string) {
			if (ch == '\\' && i + 1 < off && buf[i + 1] != '"')
				i++;
			else if (ch == '"')
				in_string = 0;
		} else if (ch == '#')
			in_comment = 1;
		else if (ch == '"')
			in_string = 1;
	}
	return in_string;
}

/* The line at off (a line start) is a comment, perhaps indented. */
static int
comment_line(const char *buf, size_t len, size_t off)
{
	size_t p = off;

	while (p < len && is_blank((unsigned char)buf[p]))
		p++;
	return p < len && buf[p] == '#' && !in_string_at(buf, off);
}

static size_t
line_of(const char *buf, size_t off)
{
	size_t i, line = 1;

	for (i = 0; i < off; i++)
		line += buf[i] == '\n';
	return line;
}

void
remove_span(const char *buf, size_t len, const struct conf_host *h,
    struct remove_span *sp)
{
	size_t s = h->start_off, e = h->end_off, ls = line_start(buf, s), q;
	int alone_before = 1, alone_after;

	memset(sp, 0, sizeof(*sp));
	for (q = ls; q < s; q++)
		if (!is_blank((unsigned char)buf[q]))
			alone_before = 0;
	/* After the "}": blanks, then perhaps a comment, then the line end. */
	q = e;
	while (q < len && is_blank((unsigned char)buf[q]))
		q++;
	if (q < len && buf[q] == '#')
		while (q < len && buf[q] != '\n')
			q++;
	alone_after = q == len || buf[q] == '\n';

	if (alone_before && alone_after) {
		/* Whole lines: from the comments above to the line end. */
		s = ls;
		e = q < len ? q + 1 : len;
		while (s > 0) {
			size_t prev = line_start(buf, s - 1);

			if (!comment_line(buf, len, prev))
				break;
			s = prev;
			sp->comment_lines++;
		}
		/* A blank line on both sides: one of them goes too. */
		if (s > 0 && e < len && blank_line(buf, len,
		    line_start(buf, s - 1)) && blank_line(buf, len, e)) {
			while (e < len && buf[e] != '\n')
				e++;
			if (e < len)
				e++;
		}
	} else if (alone_after) {
		/* Something before it on the line: the block and the rest. */
		while (s > ls && is_blank((unsigned char)buf[s - 1]))
			s--;
		e = q;
	} else {
		/* Something after it: the block and the blanks after it. */
		while (e < len && is_blank((unsigned char)buf[e]))
			e++;
	}
	sp->off = s;
	sp->len = e - s;
	sp->first_line = line_of(buf, s);
	sp->last_line = sp->first_line;
	for (q = s; q + 1 < e; q++)
		sp->last_line += buf[q] == '\n';
}

char *
remove_apply(const char *buf, size_t len, const struct remove_span *sp,
    size_t *outlen)
{
	char *out;

	if (sp->off + sp->len > len ||
	    (out = malloc(len - sp->len + 1)) == NULL)
		return NULL;
	memcpy(out, buf, sp->off);
	memcpy(out + sp->off, buf + sp->off + sp->len,
	    len - sp->off - sp->len);
	*outlen = len - sp->len;
	out[*outlen] = '\0';
	return out;
}
