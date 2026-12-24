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
 * add.c: check a new host's details against dhcpd.conf and the leases,
 * suggest an address, and write the host block into the text.
 *
 * The text is changed only by inserting the new block, so comments and
 * layout stay as they are; the block copies the indentation of the host
 * before it.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "report.h"

static int
is_name_char(int ch)
{
	return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
	    (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
}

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

/* Labels of letters, digits, '-' and '_', joined by single dots. */
static int
valid_name(const char *s)
{
	size_t i, label = 0, n = strlen(s);

	if (n == 0 || n > CONF_NAME_MAX)
		return 0;
	for (i = 0; i < n; i++) {
		if (s[i] == '.') {
			if (label == 0)
				return 0;
			label = 0;
		} else if (is_name_char((unsigned char)s[i]))
			label++;
		else
			return 0;
	}
	return label > 0;
}

static const char *
ipstr(uint32_t ip)
{
	static char buf[4][LEASE_IP_BUFSZ];
	static int i;

	i = (i + 1) % 4;
	lease_format_ip(ip, buf[i], sizeof(buf[i]));
	return buf[i];
}

/* What the user typed, for a message: shortened, vis-encoded. */
static const char *
shown(const char *text)
{
	static char buf[64];

	if (lease_vis(buf, sizeof(buf), text, strlen(text), LEASE_VIS_SPACE) >=
	    sizeof(buf))
		memcpy(buf + sizeof(buf) - 4, "...", 4);
	return buf;
}

static const struct conf_subnet *
subnet_of(const struct conf_list *c, uint32_t ip, size_t *idx)
{
	size_t i;

	for (i = 0; i < c->nsubnet; i++)
		if ((ip & c->subnet[i].mask) ==
		    (c->subnet[i].net & c->subnet[i].mask)) {
			if (idx != NULL)
				*idx = i;
			return &c->subnet[i];
		}
	return NULL;
}

static int
is_edge(const struct conf_subnet *s, uint32_t ip)
{
	return s->mask < 0xfffffffeU &&
	    ((ip & ~s->mask) == 0 || (ip | s->mask) == 0xffffffffU);
}

static int
is_ethernet(const struct conf_host *h, const uint8_t hw[6])
{
	return h->hw_len == 6 && strcmp(h->hw_type, "ethernet") == 0 &&
	    memcmp(h->hw, hw, 6) == 0;
}

int
add_check_mac(const struct conf_list *c, const char *text, uint8_t hw[6],
    char *why, size_t whylen)
{
	char buf[64], mac[3 * 6];
	size_t i, n = strlen(text), len;

	if (n == 0 || n >= sizeof(buf))
		goto bad;
	for (i = 0; i <= n; i++)
		buf[i] = text[i] == '-' ? ':' : text[i];
	if (lease_parse_hex(buf, n, hw, 6, &len) == -1 || len != 6)
		goto bad;
	for (i = 0; i < c->n; i++)
		if (is_ethernet(&c->v[i], hw)) {
			lease_format_hex(hw, 6, mac, sizeof(mac));
			snprintf(why, whylen, "%s is already the hardware "
			    "address of host %s (line %zu)", mac, c->v[i].name,
			    c->v[i].line);
			return -1;
		}
	return 0;
bad:
	snprintf(why, whylen, "\"%s\" is not a MAC address: write six pairs "
	    "of hex digits, such as 00:1a:2b:3c:4d:5e", shown(text));
	return -1;
}

int
add_check_name(const struct conf_list *c, const char *text, char *why,
    size_t whylen)
{
	size_t i;

	if (text[0] == '\0') {
		snprintf(why, whylen, "a host name is needed");
		return -1;
	}
	if (!valid_name(text)) {
		snprintf(why, whylen, "\"%s\" is not a host name: use letters, "
		    "digits, '-' and '_', in parts joined by dots, at most %d "
		    "in all", shown(text), CONF_NAME_MAX);
		return -1;
	}
	for (i = 0; i < c->n; i++)
		if (casecmp(c->v[i].name, text) == 0) {
			snprintf(why, whylen, "host %s is already declared on "
			    "line %zu", c->v[i].name, c->v[i].line);
			return -1;
		}
	return 0;
}

/* -1 if ip has an active lease of a machine other than hw's. */
static int
leased_to_other(const struct add_ctx *x, const uint8_t hw[6], uint32_t ip,
    char *why, size_t whylen)
{
	const struct lease **v;
	size_t i, n;
	int rv = 0;

	if (x->l == NULL)
		return 0;
	if (report_select(x->l, x->now, REPORT_ACTIVE, 0, &v, &n) == -1) {
		snprintf(why, whylen, "%s", strerror(errno));
		return -1;
	}
	for (i = 0; i < n && rv == 0; i++) {
		char mac[3 * LEASE_HW_MAX + 1], t[LEASE_TIME_BUFSZ];

		if (v[i]->ip != ip || (v[i]->hw_len == 6 &&
		    memcmp(v[i]->hw, hw, 6) == 0))
			continue;
		lease_format_hex(v[i]->hw, v[i]->hw_len, mac, sizeof(mac));
		lease_format_time(v[i]->ends, LEASE_TIME_TABLE, t, sizeof(t));
		snprintf(why, whylen, "%s is leased to %s until %s UTC",
		    ipstr(ip), mac[0] ? mac : "another client", t);
		rv = -1;
	}
	free(v);
	return rv;
}

int
add_check_ip(const struct add_ctx *x, const uint8_t hw[6],
    const struct conf_subnet *in, const char *text, uint32_t *ip,
    char *why, size_t whylen)
{
	const struct conf_list *c = x->c;
	const struct conf_subnet *s;
	size_t i, j;

	if (lease_parse_ip(text, strlen(text), ip) == -1) {
		snprintf(why, whylen, "\"%s\" is not an IP address",
		    shown(text));
		return -1;
	}
	if ((s = subnet_of(c, *ip, NULL)) == NULL) {
		snprintf(why, whylen, "%s is in no subnet of this file, so "
		    "dhcpd could not give it", ipstr(*ip));
		return -1;
	}
	if (in != NULL && s != in) {
		snprintf(why, whylen, "%s is not in the subnet you chose, %s "
		    "netmask %s (line %zu)", ipstr(*ip),
		    ipstr(in->net & in->mask), ipstr(in->mask), in->line);
		return -1;
	}
	if (is_edge(s, *ip)) {
		snprintf(why, whylen, "%s is the %s address of the subnet on "
		    "line %zu", ipstr(*ip), (*ip & ~s->mask) == 0 ? "network" :
		    "broadcast", s->line);
		return -1;
	}
	for (i = 0; i < c->nsubnet; i++)
		for (j = 0; j < c->subnet[i].nrange; j++) {
			const struct conf_range *r = &c->subnet[i].range[j];

			if (*ip >= r->low && *ip <= r->high) {
				snprintf(why, whylen, "%s is inside the "
				    "dynamic range %s-%s (line %zu): pick one "
				    "outside it",
				    ipstr(*ip), ipstr(r->low), ipstr(r->high),
				    r->line);
				return -1;
			}
		}
	for (i = 0; i < c->n; i++)
		for (j = 0; j < c->v[i].naddr; j++)
			if (c->v[i].addr[j].name[0] == '\0' &&
			    c->v[i].addr[j].ip == *ip) {
				snprintf(why, whylen, "%s is already the "
				    "fixed-address of host %s (line %zu)",
				    ipstr(*ip), c->v[i].name, c->v[i].line);
				return -1;
			}
	for (i = 0; i < c->noption_ip; i++)
		if (c->option_ip[i] == *ip) {
			snprintf(why, whylen, "%s is named in an option "
			    "statement, such as the router's or a name "
			    "server's", ipstr(*ip));
			return -1;
		}
	for (i = 0; i < x->nself; i++)
		if (x->self[i] == *ip) {
			snprintf(why, whylen, "%s is this machine's own "
			    "address", ipstr(*ip));
			return -1;
		}
	return leased_to_other(x, hw, *ip, why, whylen);
}

int
add_check_host_name(const char *text, char *why, size_t whylen)
{
	size_t i, n = strlen(text);

	if (n == 0 || n > ADD_OPT_MAX) {
		snprintf(why, whylen, "the name sent to the client must be 1 "
		    "to %d characters", ADD_OPT_MAX);
		return -1;
	}
	for (i = 0; i < n; i++) {
		unsigned char ch = (unsigned char)text[i];

		if (ch < 0x20 || ch > 0x7e || ch == '"' || ch == '\\') {
			snprintf(why, whylen, "\"%s\": the name sent to the "
			    "client may not hold quotes, backslashes or "
			    "control characters", shown(text));
			return -1;
		}
	}
	return 0;
}

/* Only digits and dots: dhcpd reads it as an address, never as a name. */
static int
looks_numeric(const char *s)
{
	for (; *s; s++)
		if (!(*s >= '0' && *s <= '9') && *s != '.')
			return 0;
	return 1;
}

int
add_check_ntp(const char *text, char ntp[][CONF_NAME_MAX + 1], size_t *n,
    int *names, char *why, size_t whylen)
{
	const char *p = text, *e;
	char word[CONF_NAME_MAX + 1];
	uint32_t ip;

	*n = 0;
	*names = 0;
	for (;;) {
		while (*p == ' ' || *p == '\t' || *p == ',')
			p++;
		if (*p == '\0')
			return 0;
		for (e = p; *e && *e != ' ' && *e != '\t' && *e != ','; e++)
			;
		if (*n == ADD_NTP_MAX) {
			snprintf(why, whylen, "at most %d NTP servers",
			    ADD_NTP_MAX);
			return -1;
		}
		if ((size_t)(e - p) >= sizeof(word)) {
			snprintf(why, whylen, "\"%s\" is not an IP address or "
			    "host name", shown(p));
			return -1;
		}
		memcpy(word, p, (size_t)(e - p));
		word[e - p] = '\0';
		if (lease_parse_ip(word, strlen(word), &ip) == 0)
			lease_format_ip(ip, ntp[*n], CONF_NAME_MAX + 1);
		else if (!looks_numeric(word) && valid_name(word)) {
			snprintf(ntp[*n], CONF_NAME_MAX + 1, "%s", word);
			*names = 1;
		} else {
			snprintf(why, whylen, "\"%s\" is not an IP address or "
			    "host name", shown(word));
			return -1;
		}
		(*n)++;
		p = e;
	}
}

static int
by_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

	return x < y ? -1 : x > y;
}

static int
by_low(const void *a, const void *b)
{
	const struct conf_range *x = a, *y = b;

	return x->low < y->low ? -1 : x->low > y->low;
}

/* What is not free: sorted addresses, and sorted, merged ranges. */
struct taken {
	uint32_t		*ip;
	size_t			 nip;
	struct conf_range	*r;
	size_t			 nr;
};

/* The first free address in [lo, hi], or -1. */
static int
first_free(uint32_t lo, uint32_t hi, const struct taken *tk, uint32_t *ip)
{
	size_t t = 0, k = 0;
	uint64_t x = lo;

	while (x <= hi) {
		while (k < tk->nr && tk->r[k].high < x)
			k++;
		if (k < tk->nr && tk->r[k].low <= x) {
			x = (uint64_t)tk->r[k].high + 1;
			continue;
		}
		while (t < tk->nip && tk->ip[t] < x)
			t++;
		if (t < tk->nip && tk->ip[t] == x) {
			x++;
			continue;
		}
		*ip = (uint32_t)x;
		return 0;
	}
	return -1;
}

static void
taken_free(struct taken *tk)
{
	free(tk->ip);
	free(tk->r);
}

static int
taken_build(const struct add_ctx *x, struct taken *tk)
{
	const struct conf_list *c = x->c;
	const struct lease **v = NULL;
	size_t i, j, k, nv = 0, total, nr = 0;

	memset(tk, 0, sizeof(*tk));
	if (x->l != NULL &&
	    report_select(x->l, x->now, REPORT_ALL, 0, &v, &nv) == -1)
		return -1;
	total = c->noption_ip + nv + x->nself;
	for (i = 0; i < c->n; i++)
		total += c->v[i].naddr;
	for (i = 0; i < c->nsubnet; i++)
		nr += c->subnet[i].nrange;
	if ((tk->ip = calloc(total + 1, sizeof(*tk->ip))) == NULL ||
	    (tk->r = calloc(nr + 1, sizeof(*tk->r))) == NULL) {
		free(v);
		taken_free(tk);
		return -1;
	}
	for (i = 0; i < c->n; i++)
		for (j = 0; j < c->v[i].naddr; j++)
			if (c->v[i].addr[j].name[0] == '\0')
				tk->ip[tk->nip++] = c->v[i].addr[j].ip;
	for (i = 0; i < c->noption_ip; i++)
		tk->ip[tk->nip++] = c->option_ip[i];
	for (i = 0; i < x->nself; i++)
		tk->ip[tk->nip++] = x->self[i];
	for (i = 0; i < nv; i++)
		if (report_state(v[i], x->now) != LEASE_STATE_EXPIRED)
			tk->ip[tk->nip++] = v[i]->ip;
	free(v);
	qsort(tk->ip, tk->nip, sizeof(*tk->ip), by_u32);
	for (i = 0, k = 0; k < tk->nip; k++)	/* each address once */
		if (i == 0 || tk->ip[k] != tk->ip[i - 1])
			tk->ip[i++] = tk->ip[k];
	tk->nip = i;
	for (i = 0, k = 0; i < c->nsubnet; i++)
		for (j = 0; j < c->subnet[i].nrange; j++)
			tk->r[k++] = c->subnet[i].range[j];
	qsort(tk->r, nr, sizeof(*tk->r), by_low);
	for (i = 0, k = 0; k < nr; k++)		/* merge overlaps */
		if (i > 0 && tk->r[k].low <= tk->r[i - 1].high) {
			if (tk->r[k].high > tk->r[i - 1].high)
				tk->r[i - 1].high = tk->r[k].high;
		} else
			tk->r[i++] = tk->r[k];
	tk->nr = i;
	return 0;
}

/* The usable addresses of a subnet with a prefix mask; -1 for others. */
static int
usable_span(const struct conf_subnet *s, uint32_t *lo, uint32_t *hi)
{
	uint32_t net = s->net & s->mask;

	if ((~s->mask & (~s->mask + 1)) != 0)
		return -1;
	*lo = net;
	*hi = net | ~s->mask;
	if (s->mask < 0xfffffffeU) {
		(*lo)++;
		(*hi)--;
	}
	return 0;
}

int
add_suggest_ip(const struct add_ctx *x, uint32_t near, uint32_t *ip)
{
	const struct conf_list *c = x->c;
	struct taken tk;
	size_t i, start = 0;
	uint32_t lo, hi;
	int rv = -1;

	if (c->nsubnet == 0 || taken_build(x, &tk) == -1)
		return -1;
	/* The subnet of near first, then the ones after it, wrapping round. */
	if (near != 0)
		subnet_of(c, near, &start);
	for (i = 0; i < c->nsubnet && rv == -1; i++) {
		const struct conf_subnet *s;

		s = &c->subnet[(start + i) % c->nsubnet];
		if (usable_span(s, &lo, &hi) == 0 &&
		    first_free(lo, hi, &tk, ip) == 0)
			rv = 0;
	}
	taken_free(&tk);
	return rv;
}

int
add_suggest_in(const struct add_ctx *x, size_t subnet, uint32_t *ip)
{
	struct taken tk;
	uint32_t lo, hi;
	int rv = -1;

	if (subnet >= x->c->nsubnet || taken_build(x, &tk) == -1)
		return -1;
	if (usable_span(&x->c->subnet[subnet], &lo, &hi) == 0 &&
	    first_free(lo, hi, &tk, ip) == 0)
		rv = 0;
	taken_free(&tk);
	return rv;
}

int64_t
add_free_count(const struct add_ctx *x, size_t subnet)
{
	struct taken tk;
	uint32_t lo, hi;
	int64_t n;
	size_t i, k = 0;

	if (subnet >= x->c->nsubnet ||
	    usable_span(&x->c->subnet[subnet], &lo, &hi) == -1 ||
	    taken_build(x, &tk) == -1)
		return -1;
	n = (int64_t)hi - (int64_t)lo + 1;
	/* Less the parts of ranges inside [lo, hi]: they do not overlap. */
	for (i = 0; i < tk.nr; i++) {
		uint32_t a = tk.r[i].low > lo ? tk.r[i].low : lo;
		uint32_t b = tk.r[i].high < hi ? tk.r[i].high : hi;

		if (a <= b)
			n -= (int64_t)b - (int64_t)a + 1;
	}
	/* Less taken addresses in [lo, hi] outside the ranges. */
	for (i = 0; i < tk.nip; i++) {
		uint32_t ip = tk.ip[i];

		if (ip < lo || ip > hi)
			continue;
		while (k < tk.nr && tk.r[k].high < ip)
			k++;
		if (k < tk.nr && tk.r[k].low <= ip)
			continue;
		n--;
	}
	taken_free(&tk);
	return n;
}

void
add_name_from(const char *client, char *out, size_t size)
{
	size_t i, n = 0;

	if (size == 0)
		return;
	for (i = 0; client[i] != '\0' && n + 1 < size && n < 63; i++) {
		int ch = lower((unsigned char)client[i]);

		if (!is_name_char(ch))
			ch = '-';
		if (ch == '-' && (n == 0 || out[n - 1] == '-'))
			continue;
		out[n++] = (char)ch;
	}
	while (n > 0 && out[n - 1] == '-')
		n--;
	out[n] = '\0';
}

const struct lease *
add_lease_of(const struct lease_list *l, int64_t now, const uint8_t hw[6])
{
	const struct lease **v, *found = NULL;
	size_t i, n;

	if (l == NULL || report_select(l, now, REPORT_ACTIVE, 0, &v, &n) == -1)
		return NULL;
	for (i = 0; i < n; i++)
		if (v[i]->hw_len == 6 && memcmp(v[i]->hw, hw, 6) == 0 &&
		    (found == NULL || v[i]->ends > found->ends))
			found = v[i];
	free(v);
	return found;
}

/* a followed by b, cut to fit: indentation, so a cut does no harm. */
static void
join(char *out, size_t size, const char *a, const char *b)
{
	size_t n = 0;

	for (; *a != '\0' && n + 1 < size; a++)
		out[n++] = *a;
	for (; *b != '\0' && n + 1 < size; b++)
		out[n++] = *b;
	out[n] = '\0';
}

/* What one more level of indentation is, going by outer and inner. */
static const char *
unit_of(const char *outer, const char *inner)
{
	size_t n = strlen(outer);

	if (strncmp(inner, outer, n) == 0 && inner[n] != '\0')
		return inner + n;
	return "\t";
}

int
add_find_place(const char *buf, size_t len, const struct conf_list *c,
    uint32_t ip, struct add_place *p, char *why, size_t whylen)
{
	const struct conf_subnet *s;
	const struct conf_host *h = NULL;
	size_t i, q;

	memset(p, 0, sizeof(*p));
	p->after_indent = "";
	if ((s = subnet_of(c, ip, &p->subnet)) == NULL) {
		snprintf(why, whylen, "%s is in no subnet of this file",
		    ipstr(ip));
		return -1;
	}
	if (!s->closed || s->close_off >= len) {
		snprintf(why, whylen, "the subnet on line %zu has no \"}\"",
		    s->line);
		return -1;
	}
	for (i = 0; i < c->n; i++)
		if (c->v[i].in_subnet == p->subnet + 1 &&
		    (h == NULL || c->v[i].end_off > h->end_off))
			h = &c->v[i];
	p->after = h;
	if (h != NULL) {
		snprintf(p->indent, sizeof(p->indent), "%s", h->indent);
		if (h->has_inner)
			snprintf(p->inner, sizeof(p->inner), "%s", h->inner);
		else
			join(p->inner, sizeof(p->inner), h->indent,
			    unit_of(s->indent, h->indent));
		/* After the line of its "}", unless something else is on it. */
		q = h->end_off;
		while (q < len && (buf[q] == ' ' || buf[q] == '\t'))
			q++;
		if (q < len && buf[q] == '#')
			while (q < len && buf[q] != '\n')
				q++;
		if (q < len && buf[q] == '\n')
			p->off = q + 1;
		else {
			p->off = h->end_off;
			p->newline_before = 1;
		}
	} else {
		if (s->has_body)
			snprintf(p->indent, sizeof(p->indent), "%s", s->body);
		else
			join(p->indent, sizeof(p->indent), s->indent, "\t");
		join(p->inner, sizeof(p->inner), p->indent,
		    s->has_body ? unit_of(s->indent, s->body) : "\t");
		if (s->close_alone)
			p->off = s->close_line_off;
		else {
			/* "{ ... }" on one line: the "}" moves to its own. */
			p->off = s->close_off;
			p->newline_before = 1;
			p->after_indent = s->indent;
		}
	}
	p->line = 1 + (size_t)p->newline_before;
	for (q = 0; q < p->off; q++)
		p->line += buf[q] == '\n';
	return 0;
}

char *
add_block(const struct add_entry *e, const struct add_place *p)
{
	char mac[3 * 6], ip[LEASE_IP_BUFSZ], *out = NULL;
	size_t len = 0, i;
	FILE *f;

	if ((f = open_memstream(&out, &len)) == NULL)
		return NULL;
	lease_format_hex(e->hw, 6, mac, sizeof(mac));
	lease_format_ip(e->ip, ip, sizeof(ip));
	fprintf(f, "%shost %s {\n", p->indent, e->name);
	fprintf(f, "%shardware ethernet %s;\n", p->inner, mac);
	fprintf(f, "%sfixed-address %s;\n", p->inner, ip);
	if (e->host_name[0] != '\0')
		fprintf(f, "%soption host-name \"%s\";\n", p->inner,
		    e->host_name);
	if (e->nntp > 0) {
		fprintf(f, "%soption ntp-servers ", p->inner);
		for (i = 0; i < e->nntp; i++)
			fprintf(f, "%s%s", i ? ", " : "", e->ntp[i]);
		fputs(";\n", f);
	}
	fprintf(f, "%s}\n", p->indent);
	if (fclose(f) != 0) {
		free(out);
		return NULL;
	}
	return out;
}

char *
add_insert(const char *buf, size_t len, const struct add_entry *e,
    struct add_place *p, size_t *outlen)
{
	char *block, *out;
	size_t bl, al, n;

	if (p->off > len || (block = add_block(e, p)) == NULL)
		return NULL;
	bl = strlen(block);
	al = strlen(p->after_indent);
	n = len + (size_t)p->newline_before + bl + al;
	if ((out = malloc(n + 1)) == NULL) {
		free(block);
		return NULL;
	}
	/* A line that is split ends without the blanks before the cut. */
	*outlen = p->off;
	if (p->newline_before)
		while (*outlen > 0 && (buf[*outlen - 1] == ' ' ||
		    buf[*outlen - 1] == '\t'))
			(*outlen)--;
	memcpy(out, buf, *outlen);
	if (p->newline_before)
		out[(*outlen)++] = '\n';
	memcpy(out + *outlen, block, bl);
	*outlen += bl;
	memcpy(out + *outlen, p->after_indent, al);
	*outlen += al;
	memcpy(out + *outlen, buf + p->off, len - p->off);
	*outlen += len - p->off;
	out[*outlen] = '\0';
	free(block);
	return out;
}
