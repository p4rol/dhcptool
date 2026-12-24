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
 * export.c: the hosts of dhcpd.conf as hosts(5) lines, for other tools.
 *
 * A host is written under the name dhcpd gives the client in option
 * host-name (conf.c works it out), never under the host block's name
 * alone: a client that is told no name has none to publish.  Only literal
 * IPv4 addresses are written; a fixed-address that is a DNS name is looked
 * up by dhcpd when it starts, and writing what it resolves to would make
 * the names depend on the names.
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
#include "export.h"
#include "lease.h"
#include "mem.h"

struct entry {
	uint32_t	 ip;
	const char	*name;
	size_t		 order;
	int		 dup;		/* the same line comes earlier */
};

#if defined(__GNUC__) || defined(__clang__)
static int note(struct export_notes *, size_t, const char *, ...)
    __attribute__((format(printf, 3, 4)));
#endif

static int
note(struct export_notes *notes, size_t line, const char *fmt, ...)
{
	struct export_note *v;
	va_list ap;

	if (mem_grow(&notes->v, &notes->cap, notes->n, sizeof(*notes->v),
	    16) == -1)
		return -1;
	v = &notes->v[notes->n++];
	v->line = line;
	va_start(ap, fmt);
	vsnprintf(v->msg, sizeof(v->msg), fmt, ap);
	va_end(ap);
	return 0;
}

static int
by_line(const void *a, const void *b)
{
	const struct entry *x = *(const struct entry *const *)a;
	const struct entry *y = *(const struct entry *const *)b;
	int r;

	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	if ((r = strcmp(x->name, y->name)) != 0)
		return r;
	return x->order < y->order ? -1 : x->order > y->order;
}

int
export_hosts(FILE *out, const struct conf_list *c,
    struct export_notes *notes)
{
	struct entry *e = NULL, **s = NULL;
	char ip[LEASE_IP_BUFSZ];
	size_t i, j, n = 0, cap = 0;
	int rv = -1;

	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];

		if (h->naddr == 0) {
			if (note(notes, h->line, "host %s not exported: it has "
			    "no fixed-address", h->name) == -1)
				goto out;
			continue;
		}
		if (h->host_name_from == CONF_HN_NONE) {
			if (note(notes, h->line, "host %s not exported: it is "
			    "given no name (no option host-name, and "
			    "use-host-decl-names is not on)", h->name) == -1)
				goto out;
			continue;
		}
		if (h->host_name[0] == '\0') {
			if (note(notes, h->line, "host %s not exported: its "
			    "host-name %s", h->name, h->host_name_bad ?
			    h->host_name_bad : "cannot be used") == -1)
				goto out;
			continue;
		}
		for (j = 0; j < h->naddr; j++) {
			if (h->addr[j].name[0] != '\0') {
				if (note(notes, h->line, "host %s: "
				    "fixed-address %s not exported: it is a "
				    "name, not an address", h->name,
				    h->addr[j].name) == -1)
					goto out;
				continue;
			}
			if (mem_grow(&e, &cap, n, sizeof(*e),
			    64) == -1)
				goto out;
			e[n].ip = h->addr[j].ip;
			e[n].name = h->host_name;
			e[n].order = n;
			e[n].dup = 0;
			n++;
		}
	}

	/* The same address and name twice, as in a chain of hosts: once. */
	if (n > 0) {
		if ((s = calloc(n, sizeof(*s))) == NULL)
			goto out;
		for (i = 0; i < n; i++)
			s[i] = &e[i];
		qsort(s, n, sizeof(*s), by_line);
		for (i = 1; i < n; i++)
			if (s[i]->ip == s[i - 1]->ip &&
			    strcmp(s[i]->name, s[i - 1]->name) == 0)
				s[i]->dup = 1;
	}
	for (i = 0; i < n; i++) {
		if (e[i].dup)
			continue;
		lease_format_ip(e[i].ip, ip, sizeof(ip));
		if (fprintf(out, "%s\t%s\n", ip, e[i].name) < 0)
			goto out;
	}
	if (fflush(out) == EOF || ferror(out))
		goto out;
	rv = 0;
out:
	free(s);
	free(e);
	return rv;
}

int
export_netboot(FILE *out, const struct conf_list *c,
    struct export_notes *notes)
{
	char hw[CONF_HW_BUFSZ], ip[LEASE_IP_BUFSZ];
	size_t i, j;

	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];

		if (h->filename_from == CONF_BOOT_NONE)
			continue;
		if (h->hw_len != 6 || strcmp(h->hw_type, "ethernet") != 0) {
			if (note(notes, h->line, "host %s not exported: it "
			    "netboots, but has no Ethernet address",
			    h->name) == -1)
				return -1;
			continue;
		}
		if (h->filename_bad != NULL) {
			if (note(notes, h->line, "host %s not exported: its "
			    "boot file %s", h->name, h->filename_bad) == -1)
				return -1;
			continue;
		}
		conf_format_hw(h, hw, sizeof(hw));
		snprintf(ip, sizeof(ip), "-");
		for (j = 0; j < h->naddr; j++)
			if (h->addr[j].name[0] == '\0') {
				lease_format_ip(h->addr[j].ip, ip, sizeof(ip));
				break;
			}
		if (fprintf(out, "%s\t%s\t%s\t%s\t%s\n", h->name, hw, ip,
		    h->filename, h->next_server_from == CONF_BOOT_NONE ? "-" :
		    h->next_server) < 0)
			return -1;
	}
	if (fflush(out) == EOF || ferror(out))
		return -1;
	return 0;
}

void
export_notes_free(struct export_notes *notes)
{
	free(notes->v);
	notes->v = NULL;
	notes->n = notes->cap = 0;
}
