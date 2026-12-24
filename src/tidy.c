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
 * tidy.c: indent dhcpd.conf evenly.
 *
 * The scan follows dhcpd's lexer (conflex.c), as conf.c does: '#' starts
 * a comment outside a string, and a string runs to the next '"', a
 * backslash taking the byte after it except '"'.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tidy.h"
#include "mem.h"

/* One line of the input, as the scan found it. */
struct line {
	const char	*s;		/* start of the line */
	size_t		 n;		/* without its "\n" */
	int		 newline;	/* ends in "\n" */
	int		 starts_in_string;
	int		 ends_in_string;
	size_t		 depth;		/* blocks open where its text starts */
};

static int
is_blank(int ch)
{
	return ch == ' ' || ch == '\t';
}

/* Cut the input into lines and find the depth where each one's text starts. */
static struct line *
scan(const char *buf, size_t len, size_t *nlines)
{
	const char *p = buf, *end = buf + len, *nl, *q;
	struct line *v;
	size_t k = 0, cap = 1, depth = 0;
	int in_string = 0;

	for (q = buf; q < end; q++)
		cap += *q == '\n';
	if ((v = calloc(cap, sizeof(*v))) == NULL)
		return NULL;
	while (p < end) {
		struct line *l = &v[k++];
		int in_comment = 0, at_text = !in_string;

		nl = memchr(p, '\n', (size_t)(end - p));
		l->s = p;
		l->n = (size_t)((nl ? nl : end) - p);
		l->newline = nl != NULL;
		l->starts_in_string = in_string;
		l->depth = depth;
		for (q = p; q < p + l->n; q++) {
			if (in_string) {
				if (*q == '\\' && q + 1 < p + l->n &&
				    q[1] != '"')
					q++;
				else if (*q == '"')
					in_string = 0;
				continue;
			}
			if (in_comment)
				continue;
			if (at_text && is_blank((unsigned char)*q))
				continue;
			/* Leading "}"s close their blocks before the indent. */
			if (at_text && *q == '}') {
				if (depth > 0)
					depth--;
				l->depth = depth;
				continue;
			}
			at_text = 0;
			if (*q == '#')
				in_comment = 1;
			else if (*q == '"')
				in_string = 1;
			else if (*q == '{')
				depth++;
			else if (*q == '}' && depth > 0)
				depth--;
		}
		l->ends_in_string = in_string;
		p = nl ? nl + 1 : end;
	}
	*nlines = k;
	return v;
}

/* Leading blanks as words: "none", "8 spaces", "1 tab, 4 spaces". */
static void
describe(const char *s, size_t n, char *out, size_t size)
{
	size_t i, tabs = 0, spaces = 0;

	for (i = 0; i < n; i++) {
		if (s[i] == '\t')
			tabs++;
		else
			spaces++;
	}
	if (tabs == 0 && spaces == 0)
		snprintf(out, size, "none");
	else if (tabs == 0)
		snprintf(out, size, "%zu space%s", spaces,
		    spaces == 1 ? "" : "s");
	else if (spaces == 0)
		snprintf(out, size, "%zu tab%s", tabs, tabs == 1 ? "" : "s");
	else
		snprintf(out, size, "%zu tab%s, %zu space%s", tabs,
		    tabs == 1 ? "" : "s", spaces, spaces == 1 ? "" : "s");
}

/* The unit most text lines one level deep use; a tab if none is clear. */
static void
pick_unit(const struct line *v, size_t n, struct tidy *t)
{
	size_t counts[33] = { 0 }, tabs = 0, i, k, best = 0;

	for (i = 0; i < n; i++) {
		const struct line *l = &v[i];

		if (l->starts_in_string || l->depth != 1)
			continue;
		for (k = 0; k < l->n && is_blank((unsigned char)l->s[k]); k++)
			;
		if (k == 0 || k == l->n || l->s[k] == '}' || l->s[k] == '\r')
			continue;	/* no indent, blank, or closing */
		if (memchr(l->s, '\t', k) != NULL)
			tabs++;
		else if (k <= 32)
			counts[k]++;
	}
	for (i = 1; i <= 32; i++)
		if (counts[i] > counts[best])
			best = i;
	if (best == 0 || tabs >= counts[best]) {
		snprintf(t->unit, sizeof(t->unit), "\t");
		snprintf(t->unit_desc, sizeof(t->unit_desc), "a tab");
	} else {
		memset(t->unit, ' ', best);
		t->unit[best] = '\0';
		snprintf(t->unit_desc, sizeof(t->unit_desc), "%zu spaces",
		    best);
	}
}

/* Record that line changed as what says, merging with the line before. */
static int
note(struct tidy *t, size_t line, const char *what)
{
	struct tidy_change *c;

	t->nlines++;
	if (t->nchange > 0 && t->change[t->nchange - 1].last + 1 == line &&
	    strcmp(t->change[t->nchange - 1].what, what) == 0) {
		t->change[t->nchange - 1].last = line;
		return 0;
	}
	if (mem_grow(&t->change, &t->change_cap, t->nchange,
	    sizeof(*t->change), 16) == -1)
		return -1;
	c = &t->change[t->nchange++];
	c->first = c->last = line;
	snprintf(c->what, sizeof(c->what), "%s", what);
	return 0;
}

static void
put(struct tidy *t, const char *s, size_t n)
{
	memcpy(t->text + t->len, s, n);
	t->len += n;
}

int
tidy_run(const char *buf, size_t len, struct tidy *t)
{
	struct line *v;
	char *indent = NULL;
	size_t n, i, k, cap = len + 1, unit, deepest = 0;
	int rv = -1;

	memset(t, 0, sizeof(*t));
	if ((v = scan(buf, len, &n)) == NULL)
		return -1;
	pick_unit(v, n, t);
	unit = strlen(t->unit);
	for (i = 0; i < n; i++)
		if (v[i].depth > deepest)
			deepest = v[i].depth;
	for (i = 0; i < n; i++)
		cap += v[i].depth * unit;
	if ((t->text = malloc(cap)) == NULL ||
	    (indent = malloc(deepest * unit + 1)) == NULL)
		goto out;
	for (k = 0; k < deepest * unit; k++)
		indent[k] = t->unit[k % unit];

	for (i = 0; i < n; i++) {
		const struct line *l = &v[i];
		const char *s = l->s, *e = l->s + l->n;
		char before[48], after[48], what[TIDY_WHAT_LEN];
		size_t lead, ind;
		int cr = 0, trailing = 0;

		/* A line that starts inside a string is left as it is. */
		if (l->starts_in_string) {
			put(t, l->s, l->n);
			if (l->newline)
				put(t, "\n", 1);
			continue;
		}
		while (s < e && is_blank((unsigned char)*s))
			s++;
		lead = (size_t)(s - l->s);
		if (!l->ends_in_string) {
			if (e > s && e[-1] == '\r') {
				cr = 1;
				e--;
			}
			while (e > s && is_blank((unsigned char)e[-1])) {
				e--;
				trailing = 1;
			}
		}
		ind = s == e ? 0 : l->depth * unit;
		put(t, indent, ind);
		put(t, s, (size_t)(e - s));
		if (cr)
			put(t, "\r", 1);
		if (l->newline)
			put(t, "\n", 1);

		what[0] = '\0';
		if (s == e) {
			if (lead > 0 || trailing)
				snprintf(what, sizeof(what), "blanks on an "
				    "empty line removed");
		} else {
			if (lead != ind || memcmp(l->s, indent, ind) != 0) {
				describe(l->s, lead, before, sizeof(before));
				describe(indent, ind, after, sizeof(after));
				snprintf(what, sizeof(what), "indented %s, "
				    "now %s", before, after);
			}
			if (trailing)
				snprintf(what + strlen(what),
				    sizeof(what) - strlen(what),
				    "%sblanks at the end removed",
				    what[0] ? "; " : "");
		}
		if (what[0] != '\0' && note(t, i + 1, what) == -1)
			goto out;
	}
	rv = 0;
out:
	free(indent);
	free(v);
	if (rv == -1) {
		int e = errno;

		tidy_free(t);
		errno = e;
	}
	return rv;
}

void
tidy_free(struct tidy *t)
{
	free(t->text);
	free(t->change);
	memset(t, 0, sizeof(*t));
}

/* The line at p without blanks (or "\r") at its ends; the next line. */
static const char *
next_line(const char *p, const char *end, const char **s, const char **e)
{
	const char *nl = memchr(p, '\n', (size_t)(end - p));

	*s = p;
	*e = nl ? nl : end;
	while (*s < *e && is_blank((unsigned char)**s))
		(*s)++;
	while (*e > *s && (is_blank((unsigned char)(*e)[-1]) ||
	    (*e)[-1] == '\r'))
		(*e)--;
	return nl ? nl + 1 : end;
}

int
tidy_same_lines(const char *a, size_t alen, const char *b, size_t blen)
{
	const char *pa = a, *pb = b, *ea = a + alen, *eb = b + blen;
	const char *sa, *ta, *sb, *tb;

	while (pa < ea && pb < eb) {
		pa = next_line(pa, ea, &sa, &ta);
		pb = next_line(pb, eb, &sb, &tb);
		if (ta - sa != tb - sb ||
		    memcmp(sa, sb, (size_t)(ta - sa)) != 0)
			return 0;
	}
	return pa >= ea && pb >= eb;
}
