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
 * lease.c: read and write OpenBSD dhcpd(8) lease files.
 *
 * The reader is line-based, because dhcpd's write_lease() puts each statement
 * on its own line and does not escape quoted strings: a client-hostname may
 * hold any byte from 33 to 126, '"', '\\' and ';' included.  A quoted value is
 * therefore everything between the first and the last '"' of its line.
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

#include "lease.h"
#include "mem.h"

struct span {
	const char	*p;
	size_t		 n;
};

#define SEEN_STARTS	0x001
#define SEEN_ENDS	0x002
#define SEEN_TIMESTAMP	0x004
#define SEEN_UID	0x008
#define SEEN_CLASS	0x010
#define SEEN_HARDWARE	0x020
#define SEEN_BOOTP	0x040
#define SEEN_ABANDONED	0x080
#define SEEN_HOSTNAME	0x100
#define SEEN_CLIENT	0x200

/* The statements of a lease, each with its bit. */
static const struct {
	const char	*name;
	unsigned int	 bit;
} statements[] = {
	{ "starts", SEEN_STARTS },
	{ "ends", SEEN_ENDS },
	{ "timestamp", SEEN_TIMESTAMP },
	{ "uid", SEEN_UID },
	{ "class", SEEN_CLASS },
	{ "hardware", SEEN_HARDWARE },
	{ "dynamic-bootp", SEEN_BOOTP },
	{ "abandoned", SEEN_ABANDONED },
	{ "hostname", SEEN_HOSTNAME },
	{ "client-hostname", SEEN_CLIENT },
};
#define NSTATEMENTS	(sizeof(statements) / sizeof(statements[0]))

#define SNIP_LEN	48

static int
is_ws(int c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

static int
is_digit(int c)
{
	return c >= '0' && c <= '9';
}

static int
hex_value(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static struct span
trim(struct span s)
{
	while (s.n > 0 && is_ws((unsigned char)s.p[0])) {
		s.p++;
		s.n--;
	}
	while (s.n > 0 && is_ws((unsigned char)s.p[s.n - 1]))
		s.n--;
	return s;
}

/* Take the next run of non-blanks from *rest into *word. */
static int
next_word(struct span *rest, struct span *word)
{
	size_t i = 0;

	while (i < rest->n && is_ws((unsigned char)rest->p[i]))
		i++;
	word->p = rest->p + i;
	while (i < rest->n && !is_ws((unsigned char)rest->p[i]))
		i++;
	word->n = (size_t)(rest->p + i - word->p);
	rest->p += i;
	rest->n -= i;
	return word->n > 0;
}

static int
span_eq(struct span s, const char *lit)
{
	size_t n = strlen(lit);

	return s.n == n && memcmp(s.p, lit, n) == 0;
}

/* Parse exactly n decimal digits. */
static int
digits(const char *s, size_t n, int *v)
{
	size_t i;

	*v = 0;
	for (i = 0; i < n; i++) {
		if (!is_digit((unsigned char)s[i]))
			return -1;
		*v = *v * 10 + (s[i] - '0');
	}
	return 0;
}

size_t
lease_vis(char *dst, size_t size, const char *src, size_t n,
    unsigned int flags)
{
	size_t i, o = 0, w = 0, k;
	int full = 0;
	char tmp[4];

	for (i = 0; i < n; i++) {
		unsigned char c = (unsigned char)src[i];

		if (c == '\\') {
			tmp[0] = tmp[1] = '\\';
			k = 2;
		} else if ((c > 0x20 && c < 0x7f) ||
		    (c == ' ' && (flags & LEASE_VIS_SPACE))) {
			tmp[0] = (char)c;
			k = 1;
		} else {
			tmp[0] = '\\';
			tmp[1] = (char)('0' + (c >> 6));
			tmp[2] = (char)('0' + ((c >> 3) & 7));
			tmp[3] = (char)('0' + (c & 7));
			k = 4;
		}
		/* Only whole sequences, so a cut never leaves half of one. */
		if (!full && w + k < size) {
			memcpy(dst + w, tmp, k);
			w += k;
		} else
			full = 1;
		o += k;
	}
	if (size > 0)
		dst[w] = '\0';
	return o;
}

/* Vis-encode a span for a message, shortened with "..." when long. */
static void
snip(char *buf, size_t size, struct span s)
{
	if (lease_vis(buf, size, s.p, s.n, LEASE_VIS_SPACE) >= size && size > 4)
		memcpy(buf + size - 4, "...", 4);
}

#if defined(__GNUC__) || defined(__clang__)
static void problem(struct lease_list *, size_t, const char *, ...)
    __attribute__((format(printf, 3, 4)));
#endif

static void
problem(struct lease_list *l, size_t line, const char *fmt, ...)
{
	struct lease_problem *p;
	va_list ap;

	l->problems_total++;
	if (l->nproblems >= LEASE_PROBLEMS_MAX)
		return;
	p = &l->problems[l->nproblems++];
	p->line = line;
	va_start(ap, fmt);
	vsnprintf(p->msg, sizeof(p->msg), fmt, ap);
	va_end(ap);
}

static int64_t
days_from_civil(int64_t y, unsigned int m, unsigned int d)
{
	int64_t era;
	unsigned int yoe, doy, doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = (unsigned int)(y - era * 400);
	doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (int64_t)doe - 719468;
}

static void
civil_from_days(int64_t z, int64_t *y, unsigned int *m, unsigned int *d)
{
	int64_t era;
	unsigned int doe, yoe, doy, mp;

	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = (unsigned int)(z - era * 146097);
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
	*y = (int64_t)yoe + era * 400 + (*m <= 2);
}

static int
days_in_month(int y, int m)
{
	static const int mdays[12] =
	    { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (m == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)))
		return 29;
	return mdays[m - 1];
}

int
lease_parse_time(const char *s, size_t n, int64_t *t)
{
	struct span rest = { s, n }, w[5];
	int nw = 0, wd, y, mo, d, h, mi, sec;

	while (nw < 5 && next_word(&rest, &w[nw]))
		nw++;
	if (nw < 3 || nw > 4 || (nw == 4 && !span_eq(w[3], "UTC")))
		return -1;
	if (w[0].n != 1 || digits(w[0].p, 1, &wd) == -1 || wd > 6)
		return -1;
	if (w[1].n != 10 || w[1].p[4] != '/' || w[1].p[7] != '/' ||
	    digits(w[1].p, 4, &y) == -1 || digits(w[1].p + 5, 2, &mo) == -1 ||
	    digits(w[1].p + 8, 2, &d) == -1)
		return -1;
	if (w[2].n != 8 || w[2].p[2] != ':' || w[2].p[5] != ':' ||
	    digits(w[2].p, 2, &h) == -1 || digits(w[2].p + 3, 2, &mi) == -1 ||
	    digits(w[2].p + 6, 2, &sec) == -1)
		return -1;
	if (mo < 1 || mo > 12 || d < 1 || d > days_in_month(y, mo) ||
	    h > 23 || mi > 59 || sec > 59)
		return -1;
	*t = days_from_civil(y, (unsigned int)mo, (unsigned int)d) * 86400 +
	    h * 3600 + mi * 60 + sec;
	return 0;
}

void
lease_format_time(int64_t t, int style, char *buf, size_t size)
{
	int64_t days, secs, y;
	unsigned int m, d;
	int wd;

	if (t < LEASE_TIME_MIN || t > LEASE_TIME_MAX) {
		snprintf(buf, size, "?");
		return;
	}
	days = t / 86400;
	secs = t % 86400;
	if (secs < 0) {
		secs += 86400;
		days--;
	}
	civil_from_days(days, &y, &m, &d);
	wd = (int)(((days % 7) + 7 + 4) % 7);
	switch (style) {
	case LEASE_TIME_DHCPD:
		snprintf(buf, size, "%d %04lld/%02u/%02u %02d:%02d:%02d UTC",
		    wd, (long long)y, m, d, (int)(secs / 3600),
		    (int)(secs / 60 % 60), (int)(secs % 60));
		break;
	case LEASE_TIME_ISO:
		snprintf(buf, size, "%04lld-%02u-%02uT%02d:%02d:%02dZ",
		    (long long)y, m, d, (int)(secs / 3600),
		    (int)(secs / 60 % 60), (int)(secs % 60));
		break;
	default:
		snprintf(buf, size, "%04lld-%02u-%02u %02d:%02d:%02d",
		    (long long)y, m, d, (int)(secs / 3600),
		    (int)(secs / 60 % 60), (int)(secs % 60));
		break;
	}
}

void
lease_format_ip(uint32_t ip, char *buf, size_t size)
{
	snprintf(buf, size, "%u.%u.%u.%u", (unsigned int)(ip >> 24),
	    (unsigned int)(ip >> 16 & 0xff), (unsigned int)(ip >> 8 & 0xff),
	    (unsigned int)(ip & 0xff));
}

void
lease_format_hex(const uint8_t *v, size_t n, char *buf, size_t size)
{
	static const char xd[] = "0123456789abcdef";
	size_t i, o = 0;

	if (size == 0)
		return;
	for (i = 0; i < n; i++) {
		if (o + (i > 0) + 2 + 1 > size)
			break;
		if (i > 0)
			buf[o++] = ':';
		buf[o++] = xd[v[i] >> 4];
		buf[o++] = xd[v[i] & 0xf];
	}
	buf[o] = '\0';
}

/* Four decimal octets of 1-3 digits, each at most 255. */
static int
parse_ip(struct span s, uint32_t *ip)
{
	size_t i = 0;
	int octet;

	*ip = 0;
	for (octet = 0; octet < 4; octet++) {
		unsigned int v = 0;
		size_t nd = 0;

		if (octet > 0) {
			if (i >= s.n || s.p[i] != '.')
				return -1;
			i++;
		}
		while (i < s.n && is_digit((unsigned char)s.p[i]) && nd < 3) {
			v = v * 10 + (unsigned int)(s.p[i] - '0');
			i++;
			nd++;
		}
		if (nd == 0 || v > 255)
			return -1;
		*ip = *ip << 8 | v;
	}
	return i == s.n ? 0 : -1;
}

/* Colon-separated groups of one or two hex digits, 1 to max bytes. */
static int
parse_hex(struct span s, uint8_t *v, size_t max, size_t *n)
{
	size_t i = 0;

	*n = 0;
	for (;;) {
		int hi, lo;

		if (*n >= max || i >= s.n ||
		    (hi = hex_value((unsigned char)s.p[i])) < 0)
			return -1;
		i++;
		if (i < s.n && (lo = hex_value((unsigned char)s.p[i])) >= 0) {
			hi = hi << 4 | lo;
			i++;
		}
		v[(*n)++] = (uint8_t)hi;
		if (i == s.n)
			return 0;
		if (s.p[i] != ':')
			return -1;
		i++;
	}
}

int
lease_parse_ip(const char *s, size_t n, uint32_t *ip)
{
	struct span sp = { s, n };

	return parse_ip(sp, ip);
}

int
lease_parse_hex(const char *s, size_t n, uint8_t *v, size_t max, size_t *len)
{
	struct span sp = { s, n };

	if (parse_hex(sp, v, max, len) == -1) {
		*len = 0;
		return -1;
	}
	return 0;
}

/* A value in double quotes: everything between the first and last '"'. */
static int
quoted(struct span s, struct span *in)
{
	if (s.n < 2 || s.p[0] != '"' || s.p[s.n - 1] != '"')
		return -1;
	in->p = s.p + 1;
	in->n = s.n - 2;
	return 0;
}

static int
bare_name(struct span s)
{
	size_t i;

	if (s.n == 0)
		return -1;
	for (i = 0; i < s.n; i++) {
		unsigned char c = (unsigned char)s.p[i];

		if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
		    !is_digit(c) && c != '-' && c != '_' && c != '.')
			return -1;
	}
	return 0;
}

static int
parse_name(struct span args, char *out, char *why, size_t whylen,
    const char *kw)
{
	struct span v;
	char sn[SNIP_LEN];

	if (quoted(args, &v) == -1) {
		if (bare_name(args) == -1) {
			snip(sn, sizeof(sn), args);
			snprintf(why, whylen, "bad %s \"%s\"", kw, sn);
			return -1;
		}
		v = args;
	}
	if (v.n > LEASE_NAME_MAX) {
		snprintf(why, whylen, "%s longer than %d bytes", kw,
		    LEASE_NAME_MAX);
		return -1;
	}
	memcpy(out, v.p, v.n);
	out[v.n] = '\0';
	return 0;
}

/* The value of "hardware": a type and a hexadecimal address. */
static int
parse_hardware(struct lease *le, struct span args, char *why, size_t whylen)
{
	struct span s = args, w1, w2, w3;
	char sn[SNIP_LEN];

	if (!next_word(&s, &w1) || !next_word(&s, &w2) ||
	    next_word(&s, &w3) || w1.n > LEASE_HWTYPE_MAX ||
	    bare_name(w1) == -1 ||
	    parse_hex(w2, le->hw, LEASE_HW_MAX, &le->hw_len) == -1) {
		snip(sn, sizeof(sn), args);
		snprintf(why, whylen, "bad hardware \"%s\"", sn);
		le->hw_len = 0;
		return -1;
	}
	memcpy(le->hw_type, w1.p, w1.n);
	le->hw_type[w1.n] = '\0';
	return 0;
}

/* The value of "uid": a quoted string, or hexadecimal bytes. */
static int
parse_uid(struct lease *le, struct span args, char *why, size_t whylen)
{
	struct span w;
	char sn[SNIP_LEN];

	if (quoted(args, &w) == 0) {
		if (w.n == 0 || w.n > LEASE_UID_MAX) {
			snprintf(why, whylen, "uid empty or longer than %d "
			    "bytes", LEASE_UID_MAX);
			return -1;
		}
		memcpy(le->uid, w.p, w.n);
		le->uid_len = w.n;
		return 0;
	}
	if (parse_hex(args, le->uid, LEASE_UID_MAX, &le->uid_len) == -1) {
		snip(sn, sizeof(sn), args);
		snprintf(why, whylen, "bad uid \"%s\"", sn);
		le->uid_len = 0;
		return -1;
	}
	return 0;
}

/* One statement, ";" included.  Returns 0, or -1 with a reason in why. */
static int
parse_statement(struct lease *le, unsigned int *seen, struct span line,
    char *why, size_t whylen)
{
	struct span s = line, kw, args;
	char sn[SNIP_LEN], kwbuf[SNIP_LEN];
	unsigned int bit;
	size_t i;
	int64_t t;

	if (line.p[line.n - 1] != ';') {
		snip(sn, sizeof(sn), line);
		snprintf(why, whylen, "no \";\" at the end of \"%s\"", sn);
		return -1;
	}
	s.n--;
	s = trim(s);
	if (!next_word(&s, &kw)) {
		snprintf(why, whylen, "empty statement");
		return -1;
	}
	args = trim(s);
	snip(kwbuf, sizeof(kwbuf), kw);

	for (i = 0; i < NSTATEMENTS; i++)
		if (span_eq(kw, statements[i].name))
			break;
	if (i == NSTATEMENTS) {
		snprintf(why, whylen, "unknown statement \"%s\"", kwbuf);
		return -1;
	}
	bit = statements[i].bit;
	if (*seen & bit) {
		snprintf(why, whylen, "%s given twice", kwbuf);
		return -1;
	}
	*seen |= bit;

	switch (bit) {
	case SEEN_STARTS:
	case SEEN_ENDS:
	case SEEN_TIMESTAMP:
		if (lease_parse_time(args.p, args.n, &t) == -1) {
			snip(sn, sizeof(sn), args);
			snprintf(why, whylen, "bad %s time \"%s\"", kwbuf, sn);
			return -1;
		}
		if (bit == SEEN_STARTS)
			le->starts = t;
		else if (bit == SEEN_ENDS)
			le->ends = t;
		else {
			le->timestamp = t;
			le->flags |= LEASE_HAS_TIMESTAMP;
		}
		return 0;
	case SEEN_HARDWARE:
		return parse_hardware(le, args, why, whylen);
	case SEEN_UID:
		return parse_uid(le, args, why, whylen);
	case SEEN_CLASS:
		if (args.n == 0) {
			snprintf(why, whylen, "class without a name");
			return -1;
		}
		return 0;
	case SEEN_BOOTP:
	case SEEN_ABANDONED:
		if (args.n != 0) {
			snip(sn, sizeof(sn), args);
			snprintf(why, whylen, "%s takes no value, got \"%s\"",
			    kwbuf, sn);
			return -1;
		}
		le->flags |= bit == SEEN_BOOTP ? LEASE_BOOTP : LEASE_ABANDONED;
		return 0;
	case SEEN_HOSTNAME:
		if (parse_name(args, le->hostname, why, whylen, kwbuf) == -1)
			return -1;
		le->flags |= LEASE_HAS_HOSTNAME;
		return 0;
	default:
		if (parse_name(args, le->client_hostname, why, whylen,
		    kwbuf) == -1)
			return -1;
		le->flags |= LEASE_HAS_CLIENT_HOSTNAME;
		return 0;
	}
}

/* "lease A.B.C.D {" and nothing else. */
static int
parse_header(struct span line, uint32_t *ip)
{
	struct span rest = line, w1, w2, w3, w4;

	if (!next_word(&rest, &w1) || !next_word(&rest, &w2) ||
	    !next_word(&rest, &w3) || next_word(&rest, &w4))
		return -1;
	if (!span_eq(w1, "lease") || !span_eq(w3, "{"))
		return -1;
	return parse_ip(w2, ip);
}

static int
is_header(struct span line)
{
	struct span rest = line, w;

	return next_word(&rest, &w) && span_eq(w, "lease");
}

static int
append(struct lease_list *l, const struct lease *le)
{
	if (mem_grow(&l->v, &l->cap, l->n, sizeof(*l->v),
	    64) == -1)
		return -1;
	l->v[l->n++] = *le;
	return 0;
}

int
lease_parse(const char *buf, size_t len, struct lease_list *l)
{
	const char *p = buf, *end = buf + len;
	struct lease cur;
	unsigned int seen = 0;
	size_t lineno = 0;
	int in = 0, bad = 0;
	char ip[LEASE_IP_BUFSZ] = "?", why[LEASE_PROBLEM_LEN], sn[SNIP_LEN];

	memset(&cur, 0, sizeof(cur));
	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		struct span line = { p, (size_t)((nl ? nl : end) - p) };
		int nul;

		p = nl ? nl + 1 : end;
		lineno++;
		line = trim(line);
		if (line.n == 0 || line.p[0] == '#')
			continue;
		nul = memchr(line.p, '\0', line.n) != NULL;

		if (is_header(line)) {
			if (in && !bad)
				problem(l, cur.line, "lease %s skipped: no "
				    "\"}\" before line %zu", ip, lineno);
			memset(&cur, 0, sizeof(cur));
			cur.line = lineno;
			in = 1;
			bad = 0;
			seen = 0;
			if (nul || parse_header(line, &cur.ip) == -1) {
				snip(sn, sizeof(sn), line);
				problem(l, lineno, "bad lease line \"%s\"", sn);
				bad = 1;
				snprintf(ip, sizeof(ip), "?");
			} else
				lease_format_ip(cur.ip, ip, sizeof(ip));
			continue;
		}
		if (!in) {
			if (line.n == 1 && line.p[0] == '}')
				problem(l, lineno, "\"}\" outside a lease");
			else {
				snip(sn, sizeof(sn), line);
				problem(l, lineno, "text outside a lease: "
				    "\"%s\"", sn);
			}
			continue;
		}
		if (line.n == 1 && line.p[0] == '}') {
			in = 0;
			if (bad)
				continue;
			if (!(seen & SEEN_STARTS))
				problem(l, cur.line, "lease %s skipped: no "
				    "starts time", ip);
			else if (!(seen & SEEN_ENDS))
				problem(l, cur.line, "lease %s skipped: no "
				    "ends time", ip);
			else if (append(l, &cur) == -1)
				return -1;
			continue;
		}
		if (bad)
			continue;
		if (nul) {
			problem(l, lineno, "lease %s skipped: NUL byte", ip);
			bad = 1;
		} else if (parse_statement(&cur, &seen, line, why,
		    sizeof(why)) == -1) {
			problem(l, lineno, "lease %s skipped: %s", ip, why);
			bad = 1;
		}
	}
	if (in && !bad)
		problem(l, cur.line, "lease %s skipped: no \"}\" before the "
		    "end of the file", ip);
	return 0;
}

void
lease_list_free(struct lease_list *l)
{
	free(l->v);
	l->v = NULL;
	l->n = l->cap = 0;
}

int
lease_write(FILE *f, const struct lease *le)
{
	char ip[LEASE_IP_BUFSZ], t[LEASE_TIME_BUFSZ];
	char hex[3 * LEASE_UID_MAX + 1];

	lease_format_ip(le->ip, ip, sizeof(ip));
	fprintf(f, "lease %s {\n", ip);
	lease_format_time(le->starts, LEASE_TIME_DHCPD, t, sizeof(t));
	fprintf(f, "\tstarts %s;\n", t);
	lease_format_time(le->ends, LEASE_TIME_DHCPD, t, sizeof(t));
	fprintf(f, "\tends %s;\n", t);
	/* dhcpd ends these lines with the newline of the next one. */
	if (le->hw_len > 0) {
		lease_format_hex(le->hw, le->hw_len, hex, sizeof(hex));
		fprintf(f, "\thardware %s %s;", le->hw_type, hex);
	}
	if (le->uid_len > 0) {
		lease_format_hex(le->uid, le->uid_len, hex, sizeof(hex));
		fprintf(f, "\n\tuid %s;", hex);
	}
	if (le->flags & LEASE_BOOTP)
		fputs("\n\tdynamic-bootp;", f);
	if (le->flags & LEASE_ABANDONED)
		fputs("\n\tabandoned;", f);
	if (le->flags & LEASE_HAS_CLIENT_HOSTNAME)
		fprintf(f, "\n\tclient-hostname \"%s\";", le->client_hostname);
	if (le->flags & LEASE_HAS_HOSTNAME)
		fprintf(f, "\n\thostname \"%s\";", le->hostname);
	if (le->flags & LEASE_HAS_TIMESTAMP) {
		lease_format_time(le->timestamp, LEASE_TIME_DHCPD, t,
		    sizeof(t));
		fprintf(f, "\n\ttimestamp %s;", t);
	}
	fputs("\n}\n", f);
	return ferror(f) ? -1 : 0;
}

int
lease_equal(const struct lease *a, const struct lease *b)
{
	return a->ip == b->ip && a->starts == b->starts &&
	    a->ends == b->ends && a->flags == b->flags &&
	    (!(a->flags & LEASE_HAS_TIMESTAMP) ||
	    a->timestamp == b->timestamp) &&
	    strcmp(a->hw_type, b->hw_type) == 0 && a->hw_len == b->hw_len &&
	    memcmp(a->hw, b->hw, a->hw_len) == 0 &&
	    a->uid_len == b->uid_len &&
	    memcmp(a->uid, b->uid, a->uid_len) == 0 &&
	    strcmp(a->client_hostname, b->client_hostname) == 0 &&
	    strcmp(a->hostname, b->hostname) == 0;
}
