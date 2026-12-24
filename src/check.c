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
 * check.c: find mistakes in dhcpd.conf, and conflicts between it and the
 * leases dhcpd has handed out.
 *
 * What counts as a mistake follows OpenBSD dhcpd:
 *  - Hosts with the same hardware address form a chain, and dhcpd gives a
 *    client the first host in file order that has a fixed address on the
 *    client's shared network (find_host_for_network() in memory.c).  A
 *    later host with an address on the same network is never used.
 *  - Nothing keeps a dynamic range from covering a fixed address, so dhcpd
 *    may lease a reserved address to another client.
 *  - A range not inside its subnet makes dhcpd exit (new_address_range()).
 *  - Fixed-address leases are never written to the lease file
 *    (supersede_lease()), so an active lease on a reserved address is a
 *    dynamic one.
 *  - A filename outside every host block reaches every client of the
 *    block it is in, and with it every client on that network netboots
 *    when its firmware tries the network first.  In a group, only the
 *    hosts in it get it, so that is not reported.
 * Fixed addresses given as host names are not looked up.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/stat.h>

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "report.h"
#include "subnets.h"
#include "mem.h"

/* A fixed IP address and the host that gives it. */
struct fixed {
	uint32_t		 ip;
	const struct conf_host	*h;
	size_t			 seq;	/* host index, for a stable order */
};

#if defined(__GNUC__) || defined(__clang__)
static int add(struct findings *, size_t, const char *, ...)
    __attribute__((format(printf, 3, 4)));
#endif

static int
add(struct findings *f, size_t line, const char *fmt, ...)
{
	va_list ap;

	if (mem_grow(&f->v, &f->cap, f->n, sizeof(*f->v),
	    16) == -1)
		return -1;
	f->v[f->n].line = line;
	f->v[f->n].seq = f->n;
	va_start(ap, fmt);
	vsnprintf(f->v[f->n].msg, sizeof(f->v[f->n].msg), fmt, ap);
	va_end(ap);
	f->n++;
	return 0;
}

/* Rotating buffers, so one message can show up to four addresses. */
static const char *
ipstr(uint32_t ip)
{
	static char buf[4][LEASE_IP_BUFSZ];
	static int i;

	i = (i + 1) % 4;
	lease_format_ip(ip, buf[i], sizeof(buf[i]));
	return buf[i];
}

/* The first subnet whose network holds ip, as find_grouped_subnet(). */
static const struct conf_subnet *
subnet_of(const struct conf_list *c, uint32_t ip)
{
	size_t i;

	for (i = 0; i < c->nsubnet; i++)
		if ((ip & c->subnet[i].mask) ==
		    (c->subnet[i].net & c->subnet[i].mask))
			return &c->subnet[i];
	return NULL;
}

/* Is any fixed IP address of h on shared network share? */
static int
on_share(const struct conf_list *c, const struct conf_host *h,
    unsigned int share)
{
	const struct conf_subnet *s;
	size_t i;

	for (i = 0; i < h->naddr; i++)
		if (h->addr[i].name[0] == '\0' &&
		    (s = subnet_of(c, h->addr[i].ip)) != NULL &&
		    s->share == share)
			return 1;
	return 0;
}

static int
hw_cmp(const char *ta, const uint8_t *a, size_t na, const char *tb,
    const uint8_t *b, size_t nb)
{
	int r;

	if ((r = strcmp(ta, tb)) != 0)
		return r;
	if (na != nb)
		return na < nb ? -1 : 1;
	return memcmp(a, b, na);
}

static int
host_hw_cmp(const struct conf_host *a, const struct conf_host *b)
{
	return hw_cmp(a->hw_type, a->hw, a->hw_len, b->hw_type, b->hw,
	    b->hw_len);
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

static int
by_fixed_ip(const void *a, const void *b)
{
	const struct fixed *x = a, *y = b;

	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	if (x->seq != y->seq)
		return x->seq < y->seq ? -1 : 1;
	return 0;
}

/* Hosts with a hardware address, by address, then file order. */
static int
by_hw(const void *a, const void *b)
{
	const struct conf_host *x = *(const struct conf_host *const *)a;
	const struct conf_host *y = *(const struct conf_host *const *)b;
	int r;

	if ((r = host_hw_cmp(x, y)) != 0)
		return r;
	return x < y ? -1 : x > y;
}

static int
by_name(const void *a, const void *b)
{
	const struct conf_host *x = *(const struct conf_host *const *)a;
	const struct conf_host *y = *(const struct conf_host *const *)b;
	int r;

	if ((r = casecmp(x->name, y->name)) != 0)
		return r;
	return x < y ? -1 : x > y;
}

static int
by_line(const void *a, const void *b)
{
	const struct finding *x = a, *y = b;

	if (x->line != y->line)
		return x->line < y->line ? -1 : 1;
	return x->seq < y->seq ? -1 : x->seq > y->seq;
}

/* Every fixed IP address, sorted by address and then host. */
static struct fixed *
fixed_list(const struct conf_list *c, size_t *n)
{
	struct fixed *v;
	size_t i, j, k = 0, total = 0;

	for (i = 0; i < c->n; i++)
		total += c->v[i].naddr;
	*n = 0;
	if ((v = calloc(total ? total : 1, sizeof(*v))) == NULL)
		return NULL;
	for (i = 0; i < c->n; i++)
		for (j = 0; j < c->v[i].naddr; j++)
			if (c->v[i].addr[j].name[0] == '\0') {
				v[k].ip = c->v[i].addr[j].ip;
				v[k].h = &c->v[i];
				v[k].seq = i;
				k++;
			}
	qsort(v, k, sizeof(*v), by_fixed_ip);
	*n = k;
	return v;
}

static const struct conf_host **
host_index(const struct conf_list *c, int hw_only,
    int (*cmp)(const void *, const void *), size_t *n)
{
	const struct conf_host **v;
	size_t i, k = 0;

	*n = 0;
	if ((v = calloc(c->n ? c->n : 1, sizeof(*v))) == NULL)
		return NULL;
	for (i = 0; i < c->n; i++)
		if (!hw_only || c->v[i].hw_len > 0)
			v[k++] = &c->v[i];
	qsort(v, k, sizeof(*v), cmp);
	*n = k;
	return v;
}

/* Two hosts give the same address to different machines. */
static int
check_fixed_twice(struct findings *f, const struct fixed *v, size_t n)
{
	size_t i, first = 0;

	for (i = 1; i < n; i++) {
		if (v[i].ip != v[first].ip) {
			first = i;
			continue;
		}
		if (v[i].h == v[first].h || (v[i].h->hw_len > 0 &&
		    host_hw_cmp(v[i].h, v[first].h) == 0))
			continue;
		if (add(f, v[i].h->line, "host %s: fixed-address %s is also "
		    "that of host %s (line %zu)", v[i].h->name,
		    ipstr(v[i].ip), v[first].h->name, v[first].h->line) == -1)
			return -1;
	}
	return 0;
}

/*
 * Hosts in a hardware-address chain that dhcpd does not reach: a host with
 * no fixed-address after another with none, or a fixed address on a
 * network where an earlier host in the chain has one.
 */
static int
check_hw_twice(const struct conf_list *c, struct findings *f,
    const struct conf_host **v, size_t n)
{
	const struct conf_subnet *s;
	char hw[CONF_HW_BUFSZ];
	size_t i, j, k, start = 0;

	for (i = 1; i < n; i++) {
		if (host_hw_cmp(v[i], v[start]) != 0) {
			start = i;
			continue;
		}
		conf_format_hw(v[i], hw, sizeof(hw));
		if (v[i]->naddr == 0) {
			for (j = start; j < i; j++)
				if (v[j]->naddr == 0)
					break;
			if (j < i && add(f, v[i]->line, "host %s is never "
			    "used: host %s (line %zu) has the same hardware "
			    "address %s and comes first", v[i]->name,
			    v[j]->name, v[j]->line, hw) == -1)
				return -1;
			continue;
		}
		for (k = 0; k < v[i]->naddr; k++) {
			uint32_t ip = v[i]->addr[k].ip;

			if (v[i]->addr[k].name[0] != '\0' ||
			    (s = subnet_of(c, ip)) == NULL)
				continue;
			for (j = start; j < i; j++)
				if (on_share(c, v[j], s->share))
					break;
			if (j < i && add(f, v[i]->line, "host %s: dhcpd never "
			    "gives fixed-address %s, as host %s (line %zu) has "
			    "the same hardware address %s and an address on "
			    "the same network", v[i]->name, ipstr(ip),
			    v[j]->name, v[j]->line, hw) == -1)
				return -1;
		}
	}
	return 0;
}

static int
check_names(struct findings *f, const struct conf_host **v, size_t n)
{
	size_t i, first = 0;

	for (i = 1; i < n; i++) {
		if (casecmp(v[i]->name, v[first]->name) != 0) {
			first = i;
			continue;
		}
		if (add(f, v[i]->line, "host %s: the name is also declared on "
		    "line %zu", v[i]->name, v[first]->line) == -1)
			return -1;
	}
	return 0;
}

static void
subnet_text(const struct conf_subnet *s, char *buf, size_t size)
{
	snprintf(buf, size, "subnet %s netmask %s (line %zu)", ipstr(s->net),
	    ipstr(s->mask), s->line);
}

/* Each fixed address against the subnets and ranges. */
static int
check_addresses(const struct conf_list *c, struct findings *f)
{
	const struct conf_subnet *s;
	char st[128];
	size_t i, j, k, r;

	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];

		if (h->hw_type[0] == '\0' && !h->client_id &&
		    add(f, h->line, "host %s has neither a hardware address "
		    "nor a dhcp-client-identifier, so no client matches it",
		    h->name) == -1)
			return -1;
		for (j = 0; j < h->naddr; j++) {
			uint32_t ip = h->addr[j].ip;

			if (h->addr[j].name[0] != '\0')
				continue;
			if ((s = subnet_of(c, ip)) == NULL) {
				if (add(f, h->line, "host %s: fixed-address %s "
				    "is in no subnet, so dhcpd never gives it",
				    h->name, ipstr(ip)) == -1)
					return -1;
			} else if (s->mask < 0xfffffffeU &&
			    ((ip & ~s->mask) == 0 ||
			    (ip | s->mask) == 0xffffffffU)) {
				subnet_text(s, st, sizeof(st));
				if (add(f, h->line, "host %s: fixed-address %s "
				    "is the %s address of %s", h->name,
				    ipstr(ip), (ip & ~s->mask) == 0 ?
				    "network" : "broadcast", st) == -1)
					return -1;
			}
			for (k = 0; k < c->nsubnet; k++)
				for (r = 0; r < c->subnet[k].nrange; r++) {
					const struct conf_range *rg =
					    &c->subnet[k].range[r];

					if (ip < rg->low || ip > rg->high)
						continue;
					if (add(f, h->line, "host %s: "
					    "fixed-address %s is inside the "
					    "range %s-%s (line %zu), so dhcpd "
					    "may lease it to another client",
					    h->name, ipstr(ip), ipstr(rg->low),
					    ipstr(rg->high), rg->line) == -1)
						return -1;
				}
		}
	}
	return 0;
}

static int
check_ranges(const struct conf_list *c, struct findings *f)
{
	char st[128];
	size_t i, r;

	for (i = 0; i < c->nsubnet; i++) {
		const struct conf_subnet *s = &c->subnet[i];
		uint32_t net = s->net & s->mask;

		for (r = 0; r < s->nrange; r++) {
			const struct conf_range *rg = &s->range[r];

			if ((rg->low & s->mask) == net &&
			    (rg->high & s->mask) == net)
				continue;
			subnet_text(s, st, sizeof(st));
			if (add(f, rg->line, "range %s-%s is not inside %s, so "
			    "dhcpd will not start", ipstr(rg->low),
			    ipstr(rg->high), st) == -1)
				return -1;
		}
	}
	return 0;
}

/* A filename outside every host block, but in a group. */
static int
check_boot_scope(const struct conf_list *c, struct findings *f)
{
	char where[CONF_NAME_MAX * 4 + 128], file[4 * CONF_FILE_MAX + 1];
	size_t i;

	for (i = 0; i < c->nboot_scope; i++) {
		const struct conf_boot_scope *b = &c->boot_scope[i];

		if (b->kind == CONF_SCOPE_GROUP)
			continue;
		if (b->kind == CONF_SCOPE_SUBNET)
			subnet_text(&c->subnet[b->subnet], where,
			    sizeof(where));
		else if (b->kind == CONF_SCOPE_SHARED) {
			char name[4 * CONF_NAME_MAX + 1];

			lease_vis(name, sizeof(name), b->share_name,
			    strlen(b->share_name), LEASE_VIS_SPACE);
			snprintf(where, sizeof(where), "shared-network %s "
			    "(line %zu)", name, b->block_line);
		}
		lease_vis(file, sizeof(file), b->filename,
		    strlen(b->filename), LEASE_VIS_SPACE);
		if (add(f, b->line, "filename \"%s\" is outside a host block, "
		    "so every client %s%s gets it as its boot file", file,
		    b->kind == CONF_SCOPE_TOP ? "" : "in ",
		    b->kind == CONF_SCOPE_TOP ? "of dhcpd" : where) == -1)
			return -1;
	}
	return 0;
}

static void
lease_text(const struct lease *le, const char *name, char *buf, size_t size)
{
	char hw[3 * LEASE_HW_MAX + 1], t[LEASE_TIME_BUFSZ];

	if (le->hw_len > 0)
		lease_format_hex(le->hw, le->hw_len, hw, sizeof(hw));
	else
		snprintf(hw, sizeof(hw), "a client without a hardware address");
	lease_format_time(le->ends, LEASE_TIME_TABLE, t, sizeof(t));
	snprintf(buf, size, "%s until %s UTC (%s line %zu)", hw, t, name,
	    le->line);
}

/* The file's hosts sorted two ways, for the checks of each lease. */
struct check_index {
	const struct conf_list	 *c;
	const struct fixed	 *fx;		/* by address */
	size_t			  nfx;
	const struct conf_host	**hw;		/* by hardware address */
	size_t			  nhw;
};

/* Hosts that reserve the address of lease le for another client. */
static int
check_reserved(const struct check_index *ix, const struct lease *le,
    const char *name, struct findings *f)
{
	const struct fixed *fx = ix->fx;
	char lt[CHECK_MSG_LEN / 2];
	size_t j, lo = 0, hi = ix->nfx;
	int rv = 0;

	/* Binary search, then scan. */
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (fx[mid].ip < le->ip)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (j = lo; j < ix->nfx && fx[j].ip == le->ip && rv == 0; j++) {
		const struct conf_host *h = fx[j].h;

		if (h->hw_len == 0 || (j > lo && fx[j - 1].h == h) ||
		    hw_cmp(h->hw_type, h->hw, h->hw_len, le->hw_type,
		    le->hw, le->hw_len) == 0)
			continue;
		lease_text(le, name, lt, sizeof(lt));
		rv = add(f, h->line, "host %s: fixed-address %s is leased to "
		    "%s", h->name, ipstr(le->ip), lt);
	}
	return rv;
}

/*
 * Hosts of the client of lease le, a dynamic lease, with a fixed-address
 * on the same network.
 */
static int
check_dynamic(const struct check_index *ix, const struct lease *le,
    const char *name, struct findings *f)
{
	const struct conf_host **hw = ix->hw;
	const struct conf_subnet *s;
	char lt[CHECK_MSG_LEN / 2];
	size_t j, lo = 0, hi = ix->nhw;
	int rv = 0;

	if (le->hw_len == 0 || (s = subnet_of(ix->c, le->ip)) == NULL)
		return 0;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (hw_cmp(hw[mid]->hw_type, hw[mid]->hw, hw[mid]->hw_len,
		    le->hw_type, le->hw, le->hw_len) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (j = lo; j < ix->nhw && rv == 0 && hw_cmp(hw[j]->hw_type,
	    hw[j]->hw, hw[j]->hw_len, le->hw_type, le->hw,
	    le->hw_len) == 0; j++) {
		const struct conf_host *h = hw[j];
		size_t k;
		int mine = 0;

		for (k = 0; k < h->naddr; k++)
			if (h->addr[k].name[0] == '\0' &&
			    h->addr[k].ip == le->ip)
				mine = 1;
		if (mine || !on_share(ix->c, h, s->share))
			continue;
		lease_text(le, name, lt, sizeof(lt));
		rv = add(f, h->line, "host %s has a dynamic lease on %s, on "
		    "the same network as its fixed-address: %s", h->name,
		    ipstr(le->ip), lt);
	}
	return rv;
}

/* Active leases on reserved addresses, and reserved clients on others. */
static int
check_leases(const struct check_index *ix, const struct lease_list *l,
    const char *name, int64_t now, struct findings *f)
{
	const struct lease **v;
	size_t i, n;
	int rv = 0;

	if (report_select(l, now, REPORT_ACTIVE, 0, &v, &n) == -1)
		return -1;
	for (i = 0; i < n && rv == 0; i++) {
		rv = check_reserved(ix, v[i], name, f);
		if (rv == 0)
			rv = check_dynamic(ix, v[i], name, f);
	}
	free(v);
	return rv;
}

/* Shared networks, or lone subnets, whose ranges are nearly all in use. */
static int
check_full(const struct conf_list *c, const struct lease_list *l,
    int64_t now, int full_percent, struct findings *f)
{
	struct subnet_stat *st, t;
	char what[4 * CONF_NAME_MAX + 64], free_text[64];
	size_t i, j, n;
	int rv = 0;

	if (subnets_stats(c, l, now, &st, &n) == -1)
		return -1;
	for (i = 0; i < n && rv == 0; i = j) {
		const struct conf_subnet *s = st[i].s;

		for (j = i + 1; j < n && st[j].s->share == s->share; j++)
			;
		subnets_total(&st[i], j - i, &t);
		if (t.range == 0 ||
		    (t.range - t.free) * 100 < (uint64_t)full_percent * t.range)
			continue;
		if (s->share_line > 0) {
			char name[4 * CONF_NAME_MAX + 1];

			lease_vis(name, sizeof(name), s->share_name,
			    strlen(s->share_name), LEASE_VIS_SPACE);
			snprintf(what, sizeof(what), "shared-network %s: %d%% "
			    "of its ranges are", name, subnets_used(&t));
		} else {
			char label[SUBNETS_LABEL_BUFSZ];

			subnets_label(&st[i], label, sizeof(label));
			snprintf(what, sizeof(what), "subnet %s: %d%% of its "
			    "range is", label, subnets_used(&t));
		}
		if (t.free == 0)
			snprintf(free_text, sizeof(free_text), "no addresses "
			    "free");
		else
			snprintf(free_text, sizeof(free_text), "%llu of %llu "
			    "%s free", (unsigned long long)t.free,
			    (unsigned long long)t.range,
			    t.range == 1 ? "address" : "addresses");
		rv = add(f, s->share_line > 0 ? s->share_line : s->line,
		    "%s in use, %s", what, free_text);
	}
	free(st);
	return rv;
}

int
check_run(const struct conf_list *c, const struct lease_list *l,
    const char *leases_name, int64_t now, int full_percent,
    struct findings *f)
{
	struct check_index ix;
	struct fixed *fx = NULL;
	const struct conf_host **hw = NULL, **names = NULL;
	size_t nfx, nhw, nnames;
	int rv = -1;

	if ((fx = fixed_list(c, &nfx)) == NULL ||
	    (hw = host_index(c, 1, by_hw, &nhw)) == NULL ||
	    (names = host_index(c, 0, by_name, &nnames)) == NULL)
		goto out;
	if (check_fixed_twice(f, fx, nfx) == -1 ||
	    check_hw_twice(c, f, hw, nhw) == -1 ||
	    check_names(f, names, nnames) == -1 ||
	    check_addresses(c, f) == -1 ||
	    check_ranges(c, f) == -1 ||
	    check_boot_scope(c, f) == -1)
		goto out;
	ix.c = c;
	ix.fx = fx;
	ix.nfx = nfx;
	ix.hw = hw;
	ix.nhw = nhw;
	if (l != NULL && check_leases(&ix, l, leases_name, now, f) == -1)
		goto out;
	if (l != NULL && full_percent > 0 &&
	    check_full(c, l, now, full_percent, f) == -1)
		goto out;
	/* f->v is NULL when nothing was found, and qsort() wants an array. */
	if (f->n > 1)
		qsort(f->v, f->n, sizeof(*f->v), by_line);
	rv = 0;
out:
	free(fx);
	free(hw);
	free(names);
	return rv;
}

int
check_tftp(const struct conf_list *c, const char *root, struct findings *f)
{
	char path[PATH_MAX], file[4 * CONF_FILE_MAX + 1], dir[4 * 256 + 1];
	struct stat st;
	size_t i;
	int rv;

	lease_vis(dir, sizeof(dir), root, strlen(root), LEASE_VIS_SPACE);
	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];
		const char *name = h->filename;

		if (h->filename_from == CONF_BOOT_NONE)
			continue;
		lease_vis(file, sizeof(file), name, strlen(name),
		    LEASE_VIS_SPACE);
		/* tftpd serves root as "/". */
		while (*name == '/')
			name++;
		rv = 0;
		if (snprintf(path, sizeof(path), "%s/%s", root, name) >=
		    (int)sizeof(path) || stat(path, &st) == -1)
			rv = add(f, h->line, "host %s: boot file \"%s\" is not "
			    "in %s", h->name, file, dir);
		else if (!S_ISREG(st.st_mode))
			rv = add(f, h->line, "host %s: boot file \"%s\" in %s "
			    "is not a file", h->name, file, dir);
		else if ((st.st_mode & S_IROTH) == 0)
			rv = add(f, h->line, "host %s: boot file \"%s\" in %s "
			    "cannot be read by everyone, so tftpd does not "
			    "send it", h->name, file, dir);
		if (rv == -1)
			return -1;
	}
	if (f->n > 1)
		qsort(f->v, f->n, sizeof(*f->v), by_line);
	return 0;
}

void
check_free(struct findings *f)
{
	free(f->v);
	f->v = NULL;
	f->n = f->cap = 0;
}
