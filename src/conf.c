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
 * conf.c: read the host declarations in an OpenBSD dhcpd.conf(5) file.
 *
 * Tokens are split as dhcpd's conflex.c splits them: '#' starts a comment
 * to the end of the line anywhere outside a string; "{", "}", ";" and ","
 * stand alone; a string runs from '"' to the next '"' that a backslash does
 * not escape, except that dhcpd ends a string at '"' even after a
 * backslash.  Any other run of bytes is one word, so "10.0.0.1" and
 * "00:1a:2b:3c:4d:5e" are single words here, where dhcpd reads them as
 * numbers and dots or colons.
 *
 * Statements end at ";", "{" or "}".  "host NAME {" opens a host block; in
 * it, "hardware", "fixed-address" and whether there is an "option
 * dhcp-client-identifier" are read.  "subnet NET netmask MASK {" opens a
 * subnet, whose "range" statements are read, and "shared-network NAME {"
 * groups the subnets in it.  Other statements are skipped.
 *
 * The name a host is given follows dhcpd's confpars.c: each block starts
 * with a copy of the settings of the block around it (clone_group()), so
 * "option host-name" and "use-host-decl-names" reach the blocks that open
 * after them, not those before.  A host's own option host-name counts
 * first, then one it inherits; without either, use-host-decl-names gives
 * it the host block's name.
 *
 * "filename" and "next-server" are followed the same way, for netboot: a
 * host's own statement counts first, then one it inherits.  A filename
 * outside every host block is also kept in c->boot_scope, as it reaches
 * every client of the block it is in.  dhcpd wants one quoted string after
 * filename and one word after next-server; anything else is a problem.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "mem.h"

/* Tokens kept per statement: enough for the longest fixed-address. */
#define STMT_MAX	(2 * CONF_ADDR_MAX)
#define SNIP_LEN	48

enum tok_kind {
	T_EOF,
	T_WORD,
	T_STRING,
	T_LBRACE,
	T_RBRACE,
	T_SEMI,
	T_COMMA
};

struct token {
	enum tok_kind	 kind;
	const char	*s;	/* the token as written, quotes included */
	const char	*e;
	size_t		 line;
};

struct lexer {
	const char		*p;
	const char		*end;
	size_t			 line;
	struct conf_list	*c;
	int			 open_string;	/* the file ends in a string */
};

#define B_OTHER		0
#define B_SHARED	1	/* shared-network */
#define B_SUBNET	2

/* The settings a block passes on to the blocks opened in it. */
struct scope {
	int		 decl_names;	/* use-host-decl-names is on */
	int		 has_host_name;	/* an option host-name was given */
	char		 host_name[CONF_NAME_MAX + 1];
	const char	*host_name_bad;
	/* filename and next-server, for netboot. */
	int		 has_filename;
	char		 filename[CONF_FILE_MAX + 1];
	size_t		 filename_line;
	const char	*filename_bad;
	int		 has_next_server;
	char		 next_server[CONF_NAME_MAX + 1];
	size_t		 next_server_line;
};

struct block {
	struct scope	 sc;
	size_t		 line;		/* of its "{" */
	int		 kind;
	size_t		 subnet;	/* index in c->subnet, for B_SUBNET */
	unsigned int	 share;		/* shared network it is in, or 0 */
	const struct token *share_name;	/* in the parser's share_names[] */
	size_t		 share_line;
	int		 ntp;		/* B_SHARED: has option ntp-servers */
	char		 ntp_text[CONF_NTP_TEXT]; /* B_SHARED: its values */
	size_t		 first_subnet;	/* B_SHARED: c->subnet index at "{" */
};

struct parser {
	struct conf_list	*c;
	const char		*buf;		/* the text, for offsets */
	struct token		 tok[STMT_MAX];
	size_t			 ntok;		/* kept in tok[] */
	size_t			 ntok_total;	/* in the statement */
	const char		*stmt_end;	/* just after its ";" */
	size_t			 depth;
	struct block		 block[CONF_DEPTH_MAX];
	struct token		 share_names[CONF_DEPTH_MAX];	/* by depth */
	unsigned int		 nshare;	/* shared networks so far */
	int			 in_host;
	int			 host_bad;
	size_t			 host_depth;	/* depth inside the host */
	unsigned int		 seen;
	struct conf_host	 cur;
	int			 cur_decl_names;	/* inherited by cur */
	struct scope		 top;		/* outside every block */
};

#define SEEN_HARDWARE	0x1
#define SEEN_FIXED	0x2

#if defined(__GNUC__) || defined(__clang__)
static void problem(struct conf_list *, size_t, const char *, ...)
    __attribute__((format(printf, 3, 4)));
#endif

static void
problem(struct conf_list *c, size_t line, const char *fmt, ...)
{
	struct lease_problem *p;
	va_list ap;

	c->problems_total++;
	if (c->nproblems >= LEASE_PROBLEMS_MAX)
		return;
	p = &c->problems[c->nproblems++];
	p->line = line;
	va_start(ap, fmt);
	vsnprintf(p->msg, sizeof(p->msg), fmt, ap);
	va_end(ap);
}

static int
is_ws(int c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' ||
	    c == '\f';
}

static int
is_delim(int c)
{
	return is_ws(c) || c == '#' || c == '"' || c == '{' || c == '}' ||
	    c == ';' || c == ',';
}

static int
is_name_char(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	    (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static size_t
tok_len(const struct token *t)
{
	return (size_t)(t->e - t->s);
}

static int
lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* A keyword; dhcpd ignores their case (kw_cmp() in conflex.c). */
static int
tok_is(const struct token *t, const char *word)
{
	size_t i, n = strlen(word);

	if (t->kind != T_WORD || tok_len(t) != n)
		return 0;
	for (i = 0; i < n; i++)
		if (lower((unsigned char)t->s[i]) != word[i])
			return 0;
	return 1;
}

/* Labels of letters, digits, '-' and '_', joined by single dots. */
static int
valid_name(const char *p, size_t n)
{
	size_t i, label = 0;

	if (n == 0 || n > CONF_NAME_MAX)
		return 0;
	for (i = 0; i < n; i++) {
		if (p[i] == '.') {
			if (label == 0)
				return 0;
			label = 0;
		} else if (is_name_char((unsigned char)p[i]))
			label++;
		else
			return 0;
	}
	return label > 0;
}

/* Only digits and dots: dhcpd reads it as an address, never as a name. */
static int
looks_numeric(const char *p, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (!(p[i] >= '0' && p[i] <= '9') && p[i] != '.')
			return 0;
	return 1;
}

static void
next_token(struct lexer *lx, struct token *t)
{
	const char *q;
	int c = 0;

	for (;;) {
		if (lx->p == lx->end) {
			t->kind = T_EOF;
			t->s = t->e = lx->p;
			t->line = lx->line;
			return;
		}
		c = (unsigned char)*lx->p;
		if (c == '\n') {
			lx->line++;
			lx->p++;
		} else if (is_ws(c))
			lx->p++;
		else if (c == '#') {
			q = memchr(lx->p, '\n', (size_t)(lx->end - lx->p));
			lx->p = q ? q : lx->end;
		} else
			break;
	}
	t->s = lx->p;
	t->line = lx->line;
	switch (c) {
	case '{':
	case '}':
	case ';':
	case ',':
		t->kind = c == '{' ? T_LBRACE : c == '}' ? T_RBRACE :
		    c == ';' ? T_SEMI : T_COMMA;
		t->e = ++lx->p;
		return;
	case '"':
		for (q = lx->p + 1; q < lx->end && *q != '"'; q++) {
			if (*q == '\\' && q + 1 < lx->end && q[1] != '"')
				q++;
			if (*q == '\n')
				lx->line++;
		}
		if (q == lx->end) {
			problem(lx->c, t->line, "no closing '\"' for the "
			    "string that starts here");
			lx->open_string = 1;
			lx->p = lx->end;
			t->kind = T_EOF;
			t->s = t->e = lx->end;
			return;
		}
		t->kind = T_STRING;
		t->e = lx->p = q + 1;
		return;
	default:
		q = lx->p;
		while (q < lx->end && !is_delim((unsigned char)*q))
			q++;
		t->kind = T_WORD;
		t->e = lx->p = q;
		return;
	}
}

/* The kept tokens of a statement, vis-encoded, for a message. */
static void
snip_tokens(char *buf, size_t size, const struct token *t, size_t n,
    size_t total)
{
	size_t i, w = 0, need;
	int cut = 0;

	buf[0] = '\0';
	for (i = 0; i < n && !cut; i++) {
		if (i > 0 && t[i].kind != T_COMMA) {
			if (w + 1 >= size) {
				cut = 1;
				break;
			}
			buf[w++] = ' ';
			buf[w] = '\0';
		}
		need = lease_vis(buf + w, size - w, t[i].s, tok_len(&t[i]),
		    LEASE_VIS_SPACE);
		if (need >= size - w) {
			cut = 1;
			w = strlen(buf);
		} else
			w += need;
	}
	if ((cut || n < total) && size > 4)
		memcpy(buf + (w < size - 4 ? w : size - 4), "...", 4);
}

static void
snip_stmt(char *buf, size_t size, const struct parser *ps, size_t from)
{
	if (from >= ps->ntok) {
		buf[0] = '\0';
		return;
	}
	snip_tokens(buf, size, ps->tok + from, ps->ntok - from,
	    ps->ntok_total - from);
}

/*
 * The blanks at the start of the line that p is on, into out.  Returns 1 if
 * p is the first thing on its line.  Longer runs of blanks are cut.
 */
static int
line_indent(const char *buf, const char *p, char *out, size_t size)
{
	const char *s = p, *q;
	size_t n = 0;

	while (s > buf && s[-1] != '\n')
		s--;
	for (q = s; q < p && (*q == ' ' || *q == '\t'); q++)
		if (n + 1 < size)
			out[n++] = *q;
	out[n] = '\0';
	return q == p;
}

static const char *
line_start(const char *buf, const char *p)
{
	while (p > buf && p[-1] != '\n')
		p--;
	return p;
}

static int
add_option_ip(struct conf_list *c, uint32_t ip)
{
	if (mem_grow(&c->option_ip, &c->option_ip_cap, c->noption_ip,
	    sizeof(*c->option_ip), 16) == -1)
		return -1;
	c->option_ip[c->noption_ip++] = ip;
	return 0;
}

/* The first token of a statement: note how its block is indented. */
static void
first_token(struct parser *ps, const struct token *t)
{
	struct conf_subnet *s;
	char ind[CONF_INDENT_MAX + 1];

	if (ps->depth == 0)
		return;
	if (ps->in_host && ps->depth == ps->host_depth && !ps->cur.has_inner) {
		if (t->line != ps->block[ps->depth - 1].line &&
		    line_indent(ps->buf, t->s, ind, sizeof(ind))) {
			memcpy(ps->cur.inner, ind, sizeof(ind));
			ps->cur.has_inner = 1;
		}
		return;
	}
	if (ps->in_host || ps->block[ps->depth - 1].kind != B_SUBNET)
		return;
	s = &ps->c->subnet[ps->block[ps->depth - 1].subnet];
	if (!s->has_body && t->line != ps->block[ps->depth - 1].line &&
	    line_indent(ps->buf, t->s, ind, sizeof(ind))) {
		memcpy(s->body, ind, sizeof(ind));
		s->has_body = 1;
	}
}

static void
host_problem(struct parser *ps, size_t line, const char *why)
{
	problem(ps->c, line, "host %s skipped: %s", ps->cur.name, why);
	ps->host_bad = 1;
}

static int
append(struct conf_list *c, struct conf_host *h)
{
	if (mem_grow(&c->v, &c->cap, c->n, sizeof(*c->v),
	    64) == -1)
		return -1;
	c->v[c->n++] = *h;
	h->addr = NULL;
	h->naddr = 0;
	return 0;
}

/* "hardware TYPE ADDRESS", as dhcpd's parse_hardware_param() takes it. */
static void
host_hardware(struct parser *ps)
{
	struct conf_host *h = &ps->cur;
	const struct token *t = ps->tok;
	char sn[SNIP_LEN], why[LEASE_PROBLEM_LEN];
	int ethernet;

	ethernet = ps->ntok_total == 3 && tok_is(&t[1], "ethernet");
	if (ps->ntok_total != 3 || (!ethernet &&
	    !tok_is(&t[1], "ipsec-tunnel")) || t[2].kind != T_WORD)
		goto bad;
	if (ps->seen & SEEN_HARDWARE)
		problem(ps->c, t[0].line, "host %s: hardware given twice, "
		    "the last one counts", h->name);
	ps->seen |= SEEN_HARDWARE;
	h->hw_name[0] = '\0';
	if (lease_parse_hex(t[2].s, tok_len(&t[2]), h->hw, LEASE_HW_MAX,
	    &h->hw_len) == -1) {
		/* dhcpd looks an ethernet name up in /etc/ethers. */
		if (!ethernet || looks_numeric(t[2].s, tok_len(&t[2])) ||
		    !valid_name(t[2].s, tok_len(&t[2])))
			goto bad;
		memcpy(h->hw_name, t[2].s, tok_len(&t[2]));
		h->hw_name[tok_len(&t[2])] = '\0';
	}
	snprintf(h->hw_type, sizeof(h->hw_type), "%s",
	    ethernet ? "ethernet" : "ipsec-tunnel");
	return;
bad:
	snip_stmt(sn, sizeof(sn), ps, 1);
	snprintf(why, sizeof(why), "bad hardware \"%s\"", sn);
	host_problem(ps, t[0].line, why);
}

/* "fixed-address A [, B ...]": addresses or DNS names. */
static int
host_fixed_address(struct parser *ps)
{
	struct conf_host *h = &ps->cur;
	const struct token *t = ps->tok;
	struct conf_addr *a;
	char sn[SNIP_LEN], why[LEASE_PROBLEM_LEN];
	size_t i, n;

	if (ps->ntok_total > STMT_MAX) {
		snprintf(why, sizeof(why), "more than %d addresses in "
		    "fixed-address", CONF_ADDR_MAX);
		host_problem(ps, t[0].line, why);
		return 0;
	}
	/* fixed-address A , B , C: words at odd places, commas between. */
	if (ps->ntok_total < 2 || ps->ntok_total % 2 != 0)
		goto bad;
	for (i = 1; i < ps->ntok_total; i++)
		if (t[i].kind != (i % 2 ? T_WORD : T_COMMA))
			goto bad;
	n = ps->ntok_total / 2;
	if ((a = calloc(n, sizeof(*a))) == NULL)
		return -1;
	for (i = 0; i < n; i++) {
		const struct token *w = &t[2 * i + 1];
		size_t len = tok_len(w);

		if (lease_parse_ip(w->s, len, &a[i].ip) == 0)
			continue;
		if (looks_numeric(w->s, len) || !valid_name(w->s, len)) {
			free(a);
			snip_tokens(sn, sizeof(sn), w, 1, 1);
			snprintf(why, sizeof(why), "bad fixed-address \"%s\"",
			    sn);
			host_problem(ps, w->line, why);
			return 0;
		}
		memcpy(a[i].name, w->s, len);
		a[i].name[len] = '\0';
	}
	if (ps->seen & SEEN_FIXED)
		problem(ps->c, t[0].line, "host %s: fixed-address given twice, "
		    "the last one counts", h->name);
	ps->seen |= SEEN_FIXED;
	free(h->addr);
	h->addr = a;
	h->naddr = n;
	return 0;
bad:
	snip_stmt(sn, sizeof(sn), ps, 1);
	snprintf(why, sizeof(why), "bad fixed-address \"%s\"", sn);
	host_problem(ps, t[0].line, why);
	return 0;
}

static int
tok_ip(const struct token *t, uint32_t *ip)
{
	return t->kind == T_WORD && lease_parse_ip(t->s, tok_len(t), ip) == 0;
}

/* "range [dynamic-bootp] LOW [HIGH]", as parse_address_range() takes it. */
static int
subnet_range(struct parser *ps, struct conf_subnet *s)
{
	const struct token *t = ps->tok;
	struct conf_range r;
	char sn[SNIP_LEN];
	size_t i = 1;

	if (ps->ntok_total > 1 && tok_is(&t[1], "dynamic-bootp"))
		i++;
	if (ps->ntok_total < i + 1 || ps->ntok_total > i + 2 ||
	    !tok_ip(&t[i], &r.low) ||
	    (ps->ntok_total == i + 2 ? !tok_ip(&t[i + 1], &r.high) :
	    (r.high = r.low, 0))) {
		snip_stmt(sn, sizeof(sn), ps, 1);
		problem(ps->c, t[0].line, "bad range \"%s\"", sn);
		return 0;
	}
	if (r.low > r.high) {
		uint32_t x = r.low;

		r.low = r.high;
		r.high = x;
	}
	r.line = t[0].line;
	if (mem_grow(&s->range, &s->range_cap, s->nrange, sizeof(*s->range),
	    4) == -1)
		return -1;
	s->range[s->nrange++] = r;
	return 0;
}

/*
 * The values of "option ntp-servers A, B;" as written, "A, B": printable
 * ASCII only, cut with "..." if long.
 */
static void
ntp_values(const struct parser *ps, char *out, size_t size)
{
	char word[SNIP_LEN];
	size_t i, w = 0, n;
	int cut = ps->ntok < ps->ntok_total;

	out[0] = '\0';
	for (i = 2; i < ps->ntok && !cut; i++) {
		const struct token *t = &ps->tok[i];

		/* "A, B": a comma, or a blank and the next value. */
		if (t->kind == T_COMMA)
			snprintf(word, sizeof(word), ",");
		else {
			word[0] = ' ';
			lease_vis(word + 1, sizeof(word) - 1, t->s, tok_len(t),
			    0);
		}
		n = strlen(word + (i == 2));
		if (w + n + 1 > size) {
			cut = 1;
			break;
		}
		memcpy(out + w, word + (i == 2), n + 1);
		w += n;
	}
	if (cut && size > 4)
		memcpy(out + (w < size - 4 ? w : size - 4), "...", 4);
}

/* The settings in force where the parser is: the innermost open block's. */
static struct scope *
scope_here(struct parser *ps)
{
	return ps->depth > 0 ? &ps->block[ps->depth - 1].sc : &ps->top;
}

/*
 * Hex bytes as dhcpd reads them for option host-name, "70:69": one or two
 * hex digits a byte, colons between.  dhcpd refuses a longer number.
 */
static int
hex_bytes(const struct token *t)
{
	const char *p;
	size_t digits = 0;

	if (t->kind != T_WORD)
		return 0;
	for (p = t->s; p < t->e; p++) {
		int ch = (unsigned char)*p;

		if (ch == ':') {
			if (digits == 0)
				return 0;
			digits = 0;
		} else if ((ch >= '0' && ch <= '9') ||
		    (lower(ch) >= 'a' && lower(ch) <= 'f')) {
			if (++digits > 2)
				return 0;
		} else
			return 0;
	}
	return digits > 0;
}

/*
 * "option host-name VALUE;", which dhcpd takes as a quoted string or as hex
 * bytes.  A string is read as dhcpd's read_string() reads it: a backslash
 * is dropped and the byte after it kept.  On 0, name is the name (size
 * CONF_NAME_MAX + 1), or "" with *bad saying why it cannot be used as a
 * hosts(5) name.  Returns -1 when dhcpd would refuse the statement, which
 * is then a problem.
 */
static int
read_host_name(struct parser *ps, char *name, const char **bad)
{
	const struct token *v = &ps->tok[2];
	const char *p;
	char sn[SNIP_LEN];
	size_t n = 0;
	int esc = 0, odd = 0;

	name[0] = '\0';
	*bad = NULL;
	if (ps->ntok_total == 3 && hex_bytes(v)) {
		*bad = "is given as hex bytes";
		return 0;
	}
	if (ps->ntok_total != 3 || v->kind != T_STRING) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(ps->c, ps->tok[0].line, "bad \"%s\": dhcpd wants a "
		    "quoted name or hex bytes", sn);
		return -1;
	}
	for (p = v->s + 1; p < v->e - 1; p++) {
		int ch = (unsigned char)*p;

		if (!esc && ch == '\\') {
			esc = 1;
			continue;
		}
		esc = 0;
		if (ch <= ' ' || ch >= 0x7f || ch == '#')
			odd = 1;
		if (n < CONF_NAME_MAX)
			name[n] = (char)ch;
		n++;
	}
	name[n < CONF_NAME_MAX ? n : CONF_NAME_MAX] = '\0';
	if (n == 0)
		*bad = "is empty";
	else if (n > CONF_NAME_MAX)
		*bad = "is longer than 253 bytes";
	else if (odd)
		*bad = "has blanks, \"#\" or bytes that are not printable "
		    "ASCII";
	if (*bad != NULL)
		name[0] = '\0';
	return 0;
}

/* A word or string that is exactly word, ignoring case, as strcasecmp(). */
static int
value_is(const struct token *t, const char *word)
{
	const char *s = t->s;
	size_t i, n = tok_len(t), w = strlen(word);

	if (t->kind == T_STRING) {
		s++;
		n -= 2;
	} else if (t->kind != T_WORD)
		return 0;
	if (n != w)
		return 0;
	for (i = 0; i < n; i++)
		if (lower((unsigned char)s[i]) != word[i])
			return 0;
	return 1;
}

/* "use-host-decl-names on;", as parse_boolean() takes it. */
static void
use_host_decl_names(struct parser *ps)
{
	const struct token *v = &ps->tok[1];
	char sn[SNIP_LEN];

	if (ps->ntok_total == 2 && (value_is(v, "on") || value_is(v, "true")))
		scope_here(ps)->decl_names = 1;
	else if (ps->ntok_total == 2 && (value_is(v, "off") ||
	    value_is(v, "false")))
		scope_here(ps)->decl_names = 0;
	else {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(ps->c, ps->tok[0].line, "bad \"%s\": dhcpd wants on, "
		    "off, true or false", sn);
	}
}

static int
is_host_name_option(const struct parser *ps)
{
	return ps->ntok_total > 1 && tok_is(&ps->tok[0], "option") &&
	    tok_is(&ps->tok[1], "host-name");
}

/*
 * The file name in "filename "NAME";", read as dhcpd's read_string()
 * reads it, into out (size CONF_FILE_MAX + 1), cut if long.  Returns NULL,
 * or why it cannot be used as a TFTP file name.
 */
static const char *
read_filename(const struct token *v, char *out)
{
	const char *p;
	size_t n = 0;
	int esc = 0, odd = 0;

	for (p = v->s + 1; p < v->e - 1; p++) {
		int ch = (unsigned char)*p;

		if (!esc && ch == '\\') {
			esc = 1;
			continue;
		}
		esc = 0;
		if (ch <= ' ' || ch >= 0x7f)
			odd = 1;
		if (n < CONF_FILE_MAX)
			out[n] = (char)ch;
		n++;
	}
	out[n < CONF_FILE_MAX ? n : CONF_FILE_MAX] = '\0';
	if (n == 0)
		return "is empty";
	if (n > CONF_FILE_MAX)
		return "is longer than 255 bytes";
	if (odd)
		return "has blanks or bytes that are not printable ASCII";
	return NULL;
}

/* A filename outside every host block: where it is, for check. */
static int
boot_scope(struct parser *ps, const char *filename)
{
	struct conf_list *c = ps->c;
	struct conf_boot_scope *s;

	if (mem_grow(&c->boot_scope, &c->boot_scope_cap, c->nboot_scope,
	    sizeof(*c->boot_scope), 4) == -1)
		return -1;
	s = &c->boot_scope[c->nboot_scope++];
	memset(s, 0, sizeof(*s));
	s->line = ps->tok[0].line;
	memcpy(s->filename, filename, sizeof(s->filename));
	if (ps->depth == 0) {
		s->kind = CONF_SCOPE_TOP;
		return 0;
	}
	s->block_line = ps->block[ps->depth - 1].line;
	if (ps->block[ps->depth - 1].kind == B_SUBNET) {
		s->kind = CONF_SCOPE_SUBNET;
		s->subnet = ps->block[ps->depth - 1].subnet;
	} else if (ps->block[ps->depth - 1].kind == B_SHARED) {
		const struct token *n = ps->block[ps->depth - 1].share_name;

		s->kind = CONF_SCOPE_SHARED;
		if (n != NULL) {
			const char *p = n->s;
			size_t len = tok_len(n);

			if (n->kind == T_STRING) {
				p++;
				len -= 2;
			}
			if (len > CONF_NAME_MAX)
				len = CONF_NAME_MAX;
			memcpy(s->share_name, p, len);
			s->share_name[len] = '\0';
		}
	} else
		s->kind = CONF_SCOPE_GROUP;
	return 0;
}

/* A host's own filename or next-server statement, to replace it later. */
static void
own_boot_stmt(struct parser *ps)
{
	struct conf_host *h = &ps->cur;

	if (h->nboot_stmt < CONF_BOOT_STMTS) {
		struct conf_span *sp = &h->boot_stmt[h->nboot_stmt];

		sp->off = (size_t)(ps->tok[0].s - ps->buf);
		sp->end = (size_t)(ps->stmt_end - ps->buf);
		sp->line = ps->tok[0].line;
	}
	h->nboot_stmt++;
}

/*
 * "filename "NAME";" or "next-server ADDRESS;", in a host or in a block
 * around hosts.  Returns 0, or -1 if memory runs out.
 */
static int
boot_statement(struct parser *ps)
{
	const struct token *t = ps->tok;
	struct scope *sc = scope_here(ps);
	struct conf_host *h = &ps->cur;
	char sn[SNIP_LEN], name[CONF_FILE_MAX + 1];
	const char *bad;
	uint32_t ip;

	if (!tok_is(&t[0], "filename")) {
		if (ps->ntok_total != 2 || t[1].kind != T_WORD ||
		    (!tok_ip(&t[1], &ip) && (looks_numeric(t[1].s,
		    tok_len(&t[1])) || !valid_name(t[1].s, tok_len(&t[1]))))) {
			snip_stmt(sn, sizeof(sn), ps, 0);
			problem(ps->c, t[0].line, "bad \"%s\": dhcpd wants one "
			    "address or name", sn);
			return 0;
		}
		memcpy(name, t[1].s, tok_len(&t[1]));
		name[tok_len(&t[1])] = '\0';
		if (!ps->in_host) {
			sc->has_next_server = 1;
			memcpy(sc->next_server, name, sizeof(sc->next_server));
			sc->next_server_line = t[0].line;
			return 0;
		}
		memcpy(h->next_server, name, sizeof(h->next_server));
		h->next_server_from = CONF_BOOT_OWN;
		h->next_server_line = t[0].line;
		own_boot_stmt(ps);
		return 0;
	}
	if (ps->ntok_total != 2 || t[1].kind != T_STRING) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(ps->c, t[0].line, "bad \"%s\": dhcpd wants one quoted "
		    "file name", sn);
		return 0;
	}
	bad = read_filename(&t[1], name);
	if (!ps->in_host) {
		sc->has_filename = 1;
		memcpy(sc->filename, name, sizeof(sc->filename));
		sc->filename_line = t[0].line;
		sc->filename_bad = bad;
		return boot_scope(ps, name);
	}
	memcpy(h->filename, name, sizeof(h->filename));
	h->filename_from = CONF_BOOT_OWN;
	h->filename_line = t[0].line;
	h->filename_bad = bad;
	own_boot_stmt(ps);
	return 0;
}

/* A host starts with the filename and next-server of the blocks around. */
static void
inherit_boot(struct conf_host *h, const struct scope *sc)
{
	if (sc->has_filename) {
		memcpy(h->filename, sc->filename, sizeof(h->filename));
		h->filename_from = CONF_BOOT_SCOPE;
		h->filename_line = sc->filename_line;
		h->filename_bad = sc->filename_bad;
	}
	if (sc->has_next_server) {
		memcpy(h->next_server, sc->next_server,
		    sizeof(h->next_server));
		h->next_server_from = CONF_BOOT_SCOPE;
		h->next_server_line = sc->next_server_line;
	}
}

/* A statement that ended in ";". */
static int
statement(struct parser *ps)
{
	const struct token *t = ps->tok;
	char sn[SNIP_LEN];

	if (ps->ntok_total == 0)
		return 0;
	/* Addresses that options name, such as the router's, are taken. */
	if (tok_is(&t[0], "option") || tok_is(&t[0], "next-server") ||
	    tok_is(&t[0], "server-identifier")) {
		size_t i;
		uint32_t ip;

		for (i = 1; i < ps->ntok; i++)
			if (tok_ip(&t[i], &ip) &&
			    add_option_ip(ps->c, ip) == -1)
				return -1;
		if (!ps->in_host && ps->ntok_total > 1 &&
		    tok_is(&t[1], "ntp-servers")) {
			struct block *b = ps->depth > 0 ?
			    &ps->block[ps->depth - 1] : NULL;
			char text[CONF_NTP_TEXT];

			ntp_values(ps, text, sizeof(text));
			if (b == NULL) {
				ps->c->ntp_global = 1;
				memcpy(ps->c->ntp_global_text, text,
				    sizeof(text));
			} else if (b->kind == B_SUBNET) {
				ps->c->subnet[b->subnet].has_ntp = 1;
				memcpy(ps->c->subnet[b->subnet].ntp, text,
				    sizeof(text));
			} else if (b->kind == B_SHARED) {
				b->ntp = 1;
				memcpy(b->ntp_text, text, sizeof(text));
			}
		}
	}
	if (tok_is(&t[0], "filename") || tok_is(&t[0], "next-server")) {
		if (ps->in_host && (ps->host_bad ||
		    ps->depth != ps->host_depth))
			return 0;
		return boot_statement(ps);
	}
	if (ps->in_host && ps->depth == ps->host_depth) {
		if (ps->host_bad)
			return 0;
		if (tok_is(&t[0], "hardware"))
			host_hardware(ps);
		else if (tok_is(&t[0], "fixed-address"))
			return host_fixed_address(ps);
		else if (ps->ntok_total > 1 && tok_is(&t[0], "option") &&
		    tok_is(&t[1], "dhcp-client-identifier"))
			ps->cur.client_id = 1;
		else if (is_host_name_option(ps)) {
			char name[CONF_NAME_MAX + 1];
			const char *bad;

			if (read_host_name(ps, name, &bad) == 0) {
				memcpy(ps->cur.host_name, name, sizeof(name));
				ps->cur.host_name_bad = bad;
				ps->cur.host_name_from = CONF_HN_OPTION;
			}
		} else if (tok_is(&t[0], "use-host-decl-names"))
			/* dhcpd warns, and a warning stops it starting. */
			problem(ps->c, t[0].line, "host %s: "
			    "use-host-decl-names is not allowed in a host "
			    "block", ps->cur.name);
		return 0;
	}
	if (ps->in_host)
		return 0;
	if (is_host_name_option(ps)) {
		struct scope *sc = scope_here(ps);
		char name[CONF_NAME_MAX + 1];
		const char *bad;

		if (read_host_name(ps, name, &bad) == 0) {
			memcpy(sc->host_name, name, sizeof(name));
			sc->host_name_bad = bad;
			sc->has_host_name = 1;
		}
	} else if (tok_is(&t[0], "use-host-decl-names"))
		use_host_decl_names(ps);
	else if (tok_is(&t[0], "host")) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(ps->c, t[0].line, "\"%s\" has no block in \"{ }\"", sn);
	} else if (tok_is(&t[0], "range") && ps->depth > 0 &&
	    ps->block[ps->depth - 1].kind == B_SUBNET)
		return subnet_range(ps,
		    &ps->c->subnet[ps->block[ps->depth - 1].subnet]);
	return 0;
}

/* "subnet NET netmask MASK {": fills in b, or leaves it B_OTHER. */
static int
open_subnet(struct parser *ps, struct block *b)
{
	struct conf_list *c = ps->c;
	const struct token *t = ps->tok;
	struct conf_subnet s;
	char sn[SNIP_LEN];

	memset(&s, 0, sizeof(s));
	if (ps->ntok_total != 4 || !tok_ip(&t[1], &s.net) ||
	    !tok_is(&t[2], "netmask") || !tok_ip(&t[3], &s.mask)) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(c, t[0].line, "bad subnet declaration \"%s {\"", sn);
		return 0;
	}
	/* A subnet outside a shared-network is a shared network of its own. */
	s.share = b->share ? b->share : ++ps->nshare;
	s.line = t[0].line;
	s.share_line = b->share_line;
	line_indent(ps->buf, t[0].s, s.indent, sizeof(s.indent));
	if (b->share_name != NULL) {
		const struct token *n = b->share_name;
		const char *p = n->s;
		size_t len = tok_len(n);

		if (n->kind == T_STRING) {
			p++;
			len -= 2;
		}
		if (len > CONF_NAME_MAX)
			len = CONF_NAME_MAX;
		memcpy(s.share_name, p, len);
		s.share_name[len] = '\0';
	}
	if (mem_grow(&c->subnet, &c->subnet_cap, c->nsubnet, sizeof(*c->subnet),
	    16) == -1)
		return -1;
	b->kind = B_SUBNET;
	b->subnet = c->nsubnet;
	b->share = s.share;
	c->subnet[c->nsubnet++] = s;
	return 0;
}

/*
 * A statement that ended in "{".  Returns 0, -1 when nested too deep, or -2
 * if memory runs out.
 */
static int
open_block(struct parser *ps, size_t line)
{
	const struct token *t = ps->tok;
	char sn[SNIP_LEN], why[LEASE_PROBLEM_LEN];
	struct block b;

	if (ps->depth == CONF_DEPTH_MAX) {
		problem(ps->c, line, "blocks nested more than %d deep; "
		    "the rest of the file is not read", CONF_DEPTH_MAX);
		return -1;
	}
	memset(&b, 0, sizeof(b));
	b.line = line;
	b.kind = B_OTHER;
	b.sc = *scope_here(ps);		/* dhcpd's clone_group() */
	if (ps->depth > 0) {
		b.share = ps->block[ps->depth - 1].share;
		b.share_name = ps->block[ps->depth - 1].share_name;
		b.share_line = ps->block[ps->depth - 1].share_line;
	}
	if (ps->in_host) {
		if (ps->depth == ps->host_depth && !ps->host_bad) {
			snip_stmt(sn, sizeof(sn), ps, 0);
			snprintf(why, sizeof(why), "a block inside it, "
			    "\"%s {\"", sn);
			host_problem(ps, line, why);
		}
	} else if (ps->ntok_total > 0 && tok_is(&t[0], "host")) {
		free(ps->cur.addr);
		memset(&ps->cur, 0, sizeof(ps->cur));
		ps->cur.line = t[0].line;
		ps->cur.start_off = (size_t)(t[0].s - ps->buf);
		line_indent(ps->buf, t[0].s, ps->cur.indent,
		    sizeof(ps->cur.indent));
		if (ps->depth > 0 && ps->block[ps->depth - 1].kind == B_SUBNET)
			ps->cur.in_subnet = ps->block[ps->depth - 1].subnet + 1;
		ps->in_host = 1;
		ps->host_bad = 0;
		ps->host_depth = ps->depth + 1;
		ps->seen = 0;
		ps->cur_decl_names = b.sc.decl_names;
		if (b.sc.has_host_name) {
			memcpy(ps->cur.host_name, b.sc.host_name,
			    sizeof(ps->cur.host_name));
			ps->cur.host_name_bad = b.sc.host_name_bad;
			ps->cur.host_name_from = CONF_HN_SCOPE;
		}
		inherit_boot(&ps->cur, &b.sc);
		if (ps->ntok_total != 2 || t[1].kind != T_WORD ||
		    !valid_name(t[1].s, tok_len(&t[1]))) {
			snip_stmt(sn, sizeof(sn), ps, 0);
			if (ps->ntok_total == 2 && t[1].kind == T_WORD &&
			    tok_len(&t[1]) > CONF_NAME_MAX)
				problem(ps->c, t[0].line, "host name longer "
				    "than %d bytes", CONF_NAME_MAX);
			else
				problem(ps->c, t[0].line, "bad host "
				    "declaration \"%s {\"", sn);
			ps->host_bad = 1;
		} else {
			memcpy(ps->cur.name, t[1].s, tok_len(&t[1]));
			ps->cur.name[tok_len(&t[1])] = '\0';
		}
	} else if (ps->ntok_total > 0 && tok_is(&t[0], "subnet")) {
		if (open_subnet(ps, &b) == -1)
			return -2;
	} else if (ps->ntok_total > 0 && tok_is(&t[0], "shared-network")) {
		b.kind = B_SHARED;
		b.share = ++ps->nshare;
		b.share_line = t[0].line;
		b.first_subnet = ps->c->nsubnet;
		b.share_name = NULL;
		if (ps->ntok_total == 2 && (t[1].kind == T_WORD ||
		    t[1].kind == T_STRING)) {
			ps->share_names[ps->depth] = t[1];
			b.share_name = &ps->share_names[ps->depth];
		} else {
			snip_stmt(sn, sizeof(sn), ps, 0);
			problem(ps->c, t[0].line, "bad shared-network "
			    "declaration \"%s {\"", sn);
		}
	}
	ps->block[ps->depth++] = b;
	return 0;
}

/* A "}", after any statement it ends. */
static int
close_block(struct parser *ps, const struct token *brace)
{
	char sn[SNIP_LEN], why[LEASE_PROBLEM_LEN], ind[CONF_INDENT_MAX + 1];
	int host_level = ps->in_host && ps->depth == ps->host_depth;
	size_t line = brace->line;

	if (ps->ntok_total > 0) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		if (host_level) {
			if (!ps->host_bad) {
				snprintf(why, sizeof(why), "no \";\" after "
				    "\"%s\"", sn);
				host_problem(ps, ps->tok[0].line, why);
			}
		} else
			problem(ps->c, ps->tok[0].line, "no \";\" after "
			    "\"%s\"", sn);
	}
	if (ps->depth == 0) {
		problem(ps->c, line, "\"}\" without a \"{\"");
		return 0;
	}
	ps->depth--;
	/* A shared-network's options reach every subnet in it. */
	if (ps->block[ps->depth].kind == B_SHARED && ps->block[ps->depth].ntp) {
		const struct block *sh = &ps->block[ps->depth];
		size_t i;

		for (i = sh->first_subnet; i < ps->c->nsubnet; i++)
			if (ps->c->subnet[i].share == sh->share) {
				ps->c->subnet[i].share_ntp = 1;
				memcpy(ps->c->subnet[i].share_ntp_text,
				    sh->ntp_text, CONF_NTP_TEXT);
			}
	}
	if (ps->block[ps->depth].kind == B_SUBNET && !ps->in_host) {
		struct conf_subnet *s =
		    &ps->c->subnet[ps->block[ps->depth].subnet];

		s->closed = 1;
		s->close_off = (size_t)(brace->s - ps->buf);
		s->close_alone = line_indent(ps->buf, brace->s, ind,
		    sizeof(ind));
		s->close_line_off = (size_t)(line_start(ps->buf, brace->s) -
		    ps->buf);
	}
	if (host_level) {
		ps->in_host = 0;
		ps->cur.end_off = (size_t)(brace->e - ps->buf);
		/* parse_host_declaration(): no host-name, so the block name. */
		if (ps->cur.host_name_from == CONF_HN_NONE &&
		    ps->cur_decl_names) {
			memcpy(ps->cur.host_name, ps->cur.name,
			    sizeof(ps->cur.host_name));
			ps->cur.host_name_bad = NULL;
			ps->cur.host_name_from = CONF_HN_DECL;
		}
		if (!ps->host_bad)
			return append(ps->c, &ps->cur);
	}
	return 0;
}

/* After an unclosed string, its statement has already been reported. */
static void
end_of_file(struct parser *ps, int open_string)
{
	char sn[SNIP_LEN];

	if (ps->in_host) {
		if (!ps->host_bad)
			problem(ps->c, ps->cur.line, "host %s skipped: no "
			    "\"}\" before the end of the file", ps->cur.name);
		return;
	}
	if (ps->ntok_total > 0 && !open_string) {
		snip_stmt(sn, sizeof(sn), ps, 0);
		problem(ps->c, ps->tok[0].line, "no \";\" after \"%s\" before "
		    "the end of the file", sn);
	}
	if (ps->depth > 0)
		problem(ps->c, ps->block[ps->depth - 1].line, "no \"}\" for "
		    "this \"{\" before the end of the file");
}

int
conf_parse(const char *buf, size_t len, struct conf_list *c)
{
	struct lexer lx = { buf, buf + len, 1, c, 0 };
	struct parser *ps;
	struct token t;
	int rv = 0;

	/* The parser keeps a statement's tokens: keep it off the stack. */
	if ((ps = calloc(1, sizeof(*ps))) == NULL)
		return -1;
	ps->c = c;
	ps->buf = buf;
	for (;;) {
		next_token(&lx, &t);
		if (t.kind == T_EOF) {
			end_of_file(ps, lx.open_string);
			break;
		}
		if (t.kind == T_WORD || t.kind == T_STRING ||
		    t.kind == T_COMMA) {
			if (ps->ntok_total == 0)
				first_token(ps, &t);
			if (ps->ntok < STMT_MAX)
				ps->tok[ps->ntok++] = t;
			ps->ntok_total++;
			continue;
		}
		if (t.kind == T_SEMI) {
			ps->stmt_end = t.e;
			rv = statement(ps);
		}
		else if (t.kind == T_LBRACE) {
			int ob = open_block(ps, t.line);

			if (ob == -2)
				rv = -1;
			else if (ob == -1)
				break;
		} else
			rv = close_block(ps, &t);
		if (rv == -1)
			break;
		ps->ntok = ps->ntok_total = 0;
	}
	free(ps->cur.addr);
	free(ps);
	return rv;
}

void
conf_list_free(struct conf_list *c)
{
	size_t i;

	for (i = 0; i < c->n; i++)
		free(c->v[i].addr);
	free(c->v);
	c->v = NULL;
	c->n = c->cap = 0;
	for (i = 0; i < c->nsubnet; i++)
		free(c->subnet[i].range);
	free(c->subnet);
	c->subnet = NULL;
	free(c->option_ip);
	c->option_ip = NULL;
	c->noption_ip = c->option_ip_cap = 0;
	free(c->boot_scope);
	c->boot_scope = NULL;
	c->nboot_scope = c->boot_scope_cap = 0;
	c->nsubnet = c->subnet_cap = 0;
}

int
conf_subnet_has_ntp(const struct conf_list *c, const struct conf_subnet *s)
{
	return c->ntp_global || s->has_ntp || s->share_ntp;
}

const char *
conf_subnet_ntp(const struct conf_list *c, const struct conf_subnet *s,
    const char **from)
{
	if (s->has_ntp) {
		*from = "subnet";
		return s->ntp;
	}
	if (s->share_ntp) {
		*from = "shared network";
		return s->share_ntp_text;
	}
	if (c->ntp_global) {
		*from = "file";
		return c->ntp_global_text;
	}
	*from = NULL;
	return NULL;
}

int
conf_same_tokens(const char *a, size_t alen, const char *b, size_t blen)
{
	struct conf_list *scratch;
	struct lexer la = { a, a + alen, 1, NULL, 0 };
	struct lexer lb = { b, b + blen, 1, NULL, 0 };
	struct token ta, tb;
	int same = 1;

	/* The lexer reports an open string here; nobody reads it. */
	if ((scratch = calloc(1, sizeof(*scratch))) == NULL)
		return 0;
	la.c = lb.c = scratch;
	do {
		next_token(&la, &ta);
		next_token(&lb, &tb);
		if (ta.kind != tb.kind || tok_len(&ta) != tok_len(&tb) ||
		    memcmp(ta.s, tb.s, tok_len(&ta)) != 0 ||
		    la.open_string != lb.open_string)
			same = 0;
	} while (same && ta.kind != T_EOF);
	free(scratch);
	return same;
}

void
conf_format_hw(const struct conf_host *h, char *buf, size_t size)
{
	if (h->hw_len > 0)
		lease_format_hex(h->hw, h->hw_len, buf, size);
	else
		snprintf(buf, size, "%s", h->hw_name);
}

int
conf_write_host(FILE *f, const struct conf_host *h)
{
	char hw[CONF_HW_BUFSZ], ip[LEASE_IP_BUFSZ];
	size_t i;

	fprintf(f, "host %s {\n", h->name);
	if (h->hw_type[0] != '\0') {
		conf_format_hw(h, hw, sizeof(hw));
		fprintf(f, "\thardware %s %s;\n", h->hw_type, hw);
	}
	if (h->naddr > 0) {
		fputs("\tfixed-address ", f);
		for (i = 0; i < h->naddr; i++) {
			if (i > 0)
				fputs(", ", f);
			if (h->addr[i].name[0] != '\0')
				fputs(h->addr[i].name, f);
			else {
				lease_format_ip(h->addr[i].ip, ip, sizeof(ip));
				fputs(ip, f);
			}
		}
		fputs(";\n", f);
	}
	fputs("}\n", f);
	return ferror(f) ? -1 : 0;
}

int
conf_host_equal(const struct conf_host *a, const struct conf_host *b)
{
	size_t i;

	if (strcmp(a->name, b->name) != 0 ||
	    strcmp(a->hw_type, b->hw_type) != 0 || a->hw_len != b->hw_len ||
	    memcmp(a->hw, b->hw, a->hw_len) != 0 ||
	    strcmp(a->hw_name, b->hw_name) != 0 || a->naddr != b->naddr)
		return 0;
	for (i = 0; i < a->naddr; i++)
		if (strcmp(a->addr[i].name, b->addr[i].name) != 0 ||
		    (a->addr[i].name[0] == '\0' &&
		    a->addr[i].ip != b->addr[i].ip))
			return 0;
	return 1;
}
