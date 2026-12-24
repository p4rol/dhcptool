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
 * subnets.c: how big each subnet is, and how much of its dynamic range is
 * in use.
 *
 * Counting works for any netmask, not only prefixes: the addresses of an
 * interval that belong to a subnet are counted bit by bit (count_upto()).
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "report.h"
#include "subnets.h"

struct interval {
	uint32_t	lo;
	uint32_t	hi;
};

/* Per subnet while counting: its ranges, sorted and merged. */
struct work {
	struct interval	*iv;
	size_t		 niv;
	uint32_t	 mask;
	uint32_t	 net;
	int		 edges;		/* network, broadcast not usable */
};

static int
popcount(uint32_t v)
{
	int n = 0;

	for (; v; v &= v - 1)
		n++;
	return n;
}

/* The prefix length of a mask, or -1 if its one bits are not leading. */
static int
prefix_of(uint32_t mask)
{
	int p = popcount(mask);

	if (p == 0)
		return mask == 0 ? 0 : -1;
	return mask == (uint32_t)(0xffffffffU << (32 - p)) ? p : -1;
}

/* How many x in [0, b] have (x & mask) == net. */
static uint64_t
count_upto(uint32_t b, uint32_t mask, uint32_t net)
{
	uint64_t count = 0;
	int bit;

	for (bit = 31; bit >= 0; bit--) {
		uint32_t v = (uint32_t)1 << bit;
		int fixed = (mask & v) != 0, need = (net & v) != 0;

		if (b & v) {
			/* A 0 here makes x < b whatever the bits below. */
			if (!fixed || !need)
				count += (uint64_t)1 <<
				    popcount(~mask & (v - 1));
			if (fixed && !need)
				return count;
		} else if (fixed && need)
			return count;
	}
	return count + 1;	/* x == b */
}

static uint64_t
count_in(uint32_t lo, uint32_t hi, uint32_t mask, uint32_t net)
{
	return count_upto(hi, mask, net) -
	    (lo > 0 ? count_upto(lo - 1, mask, net) : 0);
}

static int
in_subnet(const struct work *w, uint32_t ip)
{
	return (ip & w->mask) == w->net;
}

static int
usable(const struct work *w, uint32_t ip)
{
	return !w->edges || (ip != w->net && ip != (w->net | ~w->mask));
}

static int
in_ranges(const struct work *w, uint32_t ip)
{
	size_t lo = 0, hi = w->niv;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (w->iv[mid].hi < ip)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < w->niv && w->iv[lo].lo <= ip;
}

/* The first subnet in the file that holds ip, as find_grouped_subnet(). */
static const struct work *
work_of(const struct work *w, size_t n, uint32_t ip, size_t *idx)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (in_subnet(&w[i], ip)) {
			*idx = i;
			return &w[i];
		}
	return NULL;
}

static int
by_lo(const void *a, const void *b)
{
	const struct interval *x = a, *y = b;

	if (x->lo != y->lo)
		return x->lo < y->lo ? -1 : 1;
	return x->hi < y->hi ? -1 : x->hi > y->hi;
}

static int
by_ip(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

	return x < y ? -1 : x > y;
}

/* Sort and merge the ranges of s; count their usable addresses. */
static int
merge_ranges(const struct conf_subnet *s, struct work *w, uint64_t *count)
{
	size_t i, k = 0;

	*count = 0;
	if (s->nrange == 0)
		return 0;
	if ((w->iv = calloc(s->nrange, sizeof(*w->iv))) == NULL)
		return -1;
	for (i = 0; i < s->nrange; i++) {
		w->iv[i].lo = s->range[i].low;
		w->iv[i].hi = s->range[i].high;
	}
	qsort(w->iv, s->nrange, sizeof(*w->iv), by_lo);
	for (i = 1; i < s->nrange; i++) {
		if (w->iv[i].lo <= w->iv[k].hi ||
		    w->iv[i].lo == w->iv[k].hi + 1) {
			if (w->iv[i].hi > w->iv[k].hi)
				w->iv[k].hi = w->iv[i].hi;
		} else
			w->iv[++k] = w->iv[i];
	}
	w->niv = k + 1;
	for (i = 0; i < w->niv; i++)
		*count += count_in(w->iv[i].lo, w->iv[i].hi, w->mask, w->net);
	if (w->edges) {
		if (in_ranges(w, w->net))
			(*count)--;
		if (in_ranges(w, w->net | ~w->mask))
			(*count)--;
	}
	return 0;
}

/* Each fixed address once, in the first subnet that holds it. */
static int
count_fixed(const struct conf_list *c, struct work *w, struct subnet_stat *st,
    uint64_t *in_range)
{
	uint32_t *ips;
	size_t i, j, n = 0, total = 0, idx;
	const struct work *wk;

	for (i = 0; i < c->n; i++)
		total += c->v[i].naddr;
	if (total == 0)
		return 0;
	if ((ips = calloc(total, sizeof(*ips))) == NULL)
		return -1;
	for (i = 0; i < c->n; i++)
		for (j = 0; j < c->v[i].naddr; j++)
			if (c->v[i].addr[j].name[0] == '\0')
				ips[n++] = c->v[i].addr[j].ip;
	if (n > 0)
		qsort(ips, n, sizeof(*ips), by_ip);
	for (i = 0; i < n; i++) {
		if (i > 0 && ips[i] == ips[i - 1])
			continue;
		if ((wk = work_of(w, c->nsubnet, ips[i], &idx)) == NULL ||
		    !usable(wk, ips[i]))
			continue;
		st[idx].fixed++;
		if (in_ranges(wk, ips[i]))
			in_range[idx]++;
	}
	free(ips);
	return 0;
}

static int
count_leases(const struct conf_list *c, const struct lease_list *l,
    int64_t now, struct work *w, struct subnet_stat *st)
{
	const struct lease **v;
	const struct work *wk;
	size_t i, n, idx;

	if (report_select(l, now, REPORT_ALL, 0, &v, &n) == -1)
		return -1;
	for (i = 0; i < n; i++) {
		enum lease_state state = report_state(v[i], now);
		int in;

		if (state == LEASE_STATE_EXPIRED ||
		    (wk = work_of(w, c->nsubnet, v[i]->ip, &idx)) == NULL)
			continue;
		in = in_ranges(wk, v[i]->ip) && usable(wk, v[i]->ip);
		if (state == LEASE_STATE_ABANDONED) {
			if (in)
				st[idx].abandoned++;
		} else if (in)
			st[idx].leased++;
		else
			st[idx].outside++;
	}
	free(v);
	return 0;
}

static int
by_share(const void *a, const void *b)
{
	const struct subnet_stat *x = a, *y = b;

	if (x->s->share != y->s->share)
		return x->s->share < y->s->share ? -1 : 1;
	return x->s < y->s ? -1 : x->s > y->s;
}

int
subnets_stats(const struct conf_list *c, const struct lease_list *l,
    int64_t now, struct subnet_stat **out, size_t *nout)
{
	struct subnet_stat *st = NULL;
	struct work *w = NULL;
	uint64_t *in_range = NULL;
	size_t i, n = c->nsubnet;
	int rv = -1;

	*out = NULL;
	*nout = 0;
	if (n == 0)
		return 0;
	if ((st = calloc(n, sizeof(*st))) == NULL ||
	    (w = calloc(n, sizeof(*w))) == NULL ||
	    (in_range = calloc(n, sizeof(*in_range))) == NULL)
		goto out;
	for (i = 0; i < n; i++) {
		const struct conf_subnet *s = &c->subnet[i];
		uint64_t total = (uint64_t)1 << (32 - popcount(s->mask));

		w[i].mask = s->mask;
		w[i].net = s->net & s->mask;
		w[i].edges = total >= 4;
		st[i].s = s;
		st[i].net = w[i].net;
		st[i].prefix = prefix_of(s->mask);
		st[i].size = w[i].edges ? total - 2 : total;
		st[i].nsubnet = 1;
		if (merge_ranges(s, &w[i], &st[i].range) == -1)
			goto out;
	}
	if (count_fixed(c, w, st, in_range) == -1)
		goto out;
	if (l != NULL && count_leases(c, l, now, w, st) == -1)
		goto out;
	for (i = 0; i < n; i++) {
		st[i].free = st[i].range - st[i].leased - st[i].abandoned;
		st[i].unused = st[i].size - st[i].range -
		    (st[i].fixed - in_range[i]);
	}
	qsort(st, n, sizeof(*st), by_share);
	*out = st;
	*nout = n;
	st = NULL;
	rv = 0;
out:
	if (w != NULL)
		for (i = 0; i < n; i++)
			free(w[i].iv);
	free(w);
	free(in_range);
	free(st);
	return rv;
}

void
subnets_total(const struct subnet_stat *v, size_t n, struct subnet_stat *t)
{
	size_t i;

	memset(t, 0, sizeof(*t));
	t->prefix = -1;
	if (n == 0)
		return;
	t->s = v[0].s;
	t->net = v[0].net;
	t->nsubnet = n;
	for (i = 0; i < n; i++) {
		t->size += v[i].size;
		t->fixed += v[i].fixed;
		t->range += v[i].range;
		t->leased += v[i].leased;
		t->abandoned += v[i].abandoned;
		t->free += v[i].free;
		t->unused += v[i].unused;
		t->outside += v[i].outside;
	}
}

int
subnets_used(const struct subnet_stat *st)
{
	if (st->range == 0)
		return -1;
	return (int)((st->range - st->free) * 100 / st->range);
}

void
subnets_label(const struct subnet_stat *st, char *buf, size_t size)
{
	char net[LEASE_IP_BUFSZ], mask[LEASE_IP_BUFSZ];

	lease_format_ip(st->net, net, sizeof(net));
	if (st->prefix >= 0)
		snprintf(buf, size, "%s/%d", net, st->prefix);
	else {
		lease_format_ip(st->s->mask, mask, sizeof(mask));
		snprintf(buf, size, "%s/%s", net, mask);
	}
}

/* The table, built as text first so the columns can be sized. */

enum col {
	C_SIZE, C_FIXED, C_RANGE, C_LEASED, C_ABANDONED, C_FREE, C_USED,
	C_UNUSED, C_OUTSIDE, NCOL
};

static const char *const col_name[NCOL] = {
	"Size", "Fixed", "Range", "Leased", "Abandoned", "Free", "Used",
	"Unused", "Outside range"
};

#define NAME_BUFSZ	(4 * CONF_NAME_MAX + 16)

struct row {
	char	label[NAME_BUFSZ];
	char	cell[NCOL][24];
};

static void
fill_row(struct row *r, const struct subnet_stat *st, int leases)
{
	int used = subnets_used(st);

	snprintf(r->cell[C_SIZE], 24, "%llu", (unsigned long long)st->size);
	snprintf(r->cell[C_FIXED], 24, "%llu", (unsigned long long)st->fixed);
	snprintf(r->cell[C_RANGE], 24, "%llu", (unsigned long long)st->range);
	snprintf(r->cell[C_UNUSED], 24, "%llu",
	    (unsigned long long)st->unused);
	if (!leases) {
		snprintf(r->cell[C_LEASED], 24, "-");
		snprintf(r->cell[C_FREE], 24, "-");
		snprintf(r->cell[C_USED], 24, "-");
		return;
	}
	snprintf(r->cell[C_LEASED], 24, "%llu",
	    (unsigned long long)st->leased);
	snprintf(r->cell[C_ABANDONED], 24, "%llu",
	    (unsigned long long)st->abandoned);
	snprintf(r->cell[C_FREE], 24, "%llu", (unsigned long long)st->free);
	snprintf(r->cell[C_OUTSIDE], 24, "%llu",
	    (unsigned long long)st->outside);
	if (used < 0)
		snprintf(r->cell[C_USED], 24, "-");
	else
		snprintf(r->cell[C_USED], 24, "%d%%", used);
}

static void
total_label(const struct subnet_stat *t, char *buf, size_t size)
{
	char name[4 * CONF_NAME_MAX + 1];	/* vis needs 4 bytes a byte */
	const char *s = t->s->share_name;

	lease_vis(name, sizeof(name), s, strlen(s), LEASE_VIS_SPACE);
	snprintf(buf, size, "%s (total)", name[0] ? name : "shared-network");
}

int
subnets_table(FILE *f, const struct subnet_stat *v, size_t n, int leases)
{
	struct row *rows;
	size_t i, j, start, nrow = 0, width[NCOL], wlabel = strlen("Subnet");
	int show[NCOL];

	/* At most one total row per two subnets. */
	if ((rows = calloc(n + n / 2 + 1, sizeof(*rows))) == NULL)
		return -1;
	for (i = 0; i < n; i = j) {
		for (j = i + 1; j < n && v[j].s->share == v[i].s->share; j++)
			;
		for (start = i; start < j; start++) {
			subnets_label(&v[start], rows[nrow].label,
			    sizeof(rows[nrow].label));
			fill_row(&rows[nrow++], &v[start], leases);
		}
		if (j - i >= 2) {
			struct subnet_stat t;

			subnets_total(&v[i], j - i, &t);
			total_label(&t, rows[nrow].label,
			    sizeof(rows[nrow].label));
			fill_row(&rows[nrow++], &t, leases);
		}
	}

	for (i = 0; i < NCOL; i++) {
		show[i] = 1;
		width[i] = strlen(col_name[i]);
	}
	show[C_ABANDONED] = show[C_OUTSIDE] = 0;
	for (i = 0; leases && i < n; i++) {
		show[C_ABANDONED] |= v[i].abandoned > 0;
		show[C_OUTSIDE] |= v[i].outside > 0;
	}
	for (i = 0; i < nrow; i++) {
		if (strlen(rows[i].label) > wlabel)
			wlabel = strlen(rows[i].label);
		for (j = 0; j < NCOL; j++)
			if (strlen(rows[i].cell[j]) > width[j])
				width[j] = strlen(rows[i].cell[j]);
	}

	fprintf(f, "%-*s", (int)wlabel, "Subnet");
	for (j = 0; j < NCOL; j++)
		if (show[j])
			fprintf(f, "  %*s", (int)width[j], col_name[j]);
	fputc('\n', f);
	for (i = 0; i < nrow; i++) {
		fprintf(f, "%-*s", (int)wlabel, rows[i].label);
		for (j = 0; j < NCOL; j++)
			if (show[j])
				fprintf(f, "  %*s", (int)width[j],
				    rows[i].cell[j]);
		fputc('\n', f);
	}
	free(rows);
	return 0;
}

void
subnets_csv(FILE *f, const struct subnet_stat *v, size_t n, int leases)
{
	char net[LEASE_IP_BUFSZ], mask[LEASE_IP_BUFSZ], name[NAME_BUFSZ];
	size_t i;

	fputs("network,netmask,prefix,shared_network,size,fixed,range,leased,"
	    "abandoned,free,unused,outside_range\n", f);
	for (i = 0; i < n; i++) {
		const struct subnet_stat *st = &v[i];
		const char *s = st->s->share_name;

		lease_format_ip(st->net, net, sizeof(net));
		lease_format_ip(st->s->mask, mask, sizeof(mask));
		fprintf(f, "%s,%s,", net, mask);
		if (st->prefix >= 0)
			fprintf(f, "%d", st->prefix);
		fputc(',', f);
		lease_vis(name, sizeof(name), s, strlen(s), LEASE_VIS_SPACE);
		report_csv_field(f, name);
		fprintf(f, ",%llu,%llu,%llu,", (unsigned long long)st->size,
		    (unsigned long long)st->fixed,
		    (unsigned long long)st->range);
		if (leases)
			fprintf(f, "%llu,%llu,%llu,",
			    (unsigned long long)st->leased,
			    (unsigned long long)st->abandoned,
			    (unsigned long long)st->free);
		else
			fputs(",,,", f);
		fprintf(f, "%llu,", (unsigned long long)st->unused);
		if (leases)
			fprintf(f, "%llu", (unsigned long long)st->outside);
		fputc('\n', f);
	}
}
