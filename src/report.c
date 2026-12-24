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
 * report.c: choose lease records and print them.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"
#include "report.h"

#define VIS_NAME_BUFSZ	(4 * LEASE_NAME_MAX + 1)
#define HEX_BUFSZ	(3 * LEASE_UID_MAX + 1)

enum lease_state
report_state(const struct lease *le, int64_t now)
{
	if (le->flags & LEASE_ABANDONED)
		return LEASE_STATE_ABANDONED;
	return le->ends > now ? LEASE_STATE_ACTIVE : LEASE_STATE_EXPIRED;
}

const char *
report_state_name(enum lease_state st)
{
	switch (st) {
	case LEASE_STATE_ACTIVE:
		return "active";
	case LEASE_STATE_ABANDONED:
		return "abandoned";
	default:
		return "expired";
	}
}

static int
wanted(const struct lease *le, int64_t now, int states)
{
	int bit = report_state(le, now) == LEASE_STATE_ACTIVE ?
	    REPORT_ACTIVE : REPORT_EXPIRED;

	return (states & bit) != 0;
}

static int
by_ip_then_line(const void *a, const void *b)
{
	const struct lease *x = *(const struct lease *const *)a;
	const struct lease *y = *(const struct lease *const *)b;

	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	if (x->line != y->line)
		return x->line < y->line ? -1 : 1;
	return 0;
}

int
report_select(const struct lease_list *l, int64_t now, int states,
    int history, const struct lease ***out, size_t *nout)
{
	const struct lease **v;
	size_t i, n = 0;

	*out = NULL;
	*nout = 0;
	if (l->n == 0)
		return 0;
	if (l->n > SIZE_MAX / sizeof(*v)) {
		errno = ENOMEM;
		return -1;
	}
	if ((v = malloc(l->n * sizeof(*v))) == NULL)
		return -1;
	for (i = 0; i < l->n; i++)
		v[i] = &l->v[i];
	qsort(v, l->n, sizeof(*v), by_ip_then_line);
	for (i = 0; i < l->n; i++) {
		/* Without history, the last record for an address wins. */
		if (!history && i + 1 < l->n && v[i + 1]->ip == v[i]->ip)
			continue;
		if (wanted(v[i], now, states))
			v[n++] = v[i];
	}
	if (n == 0) {
		free(v);
		return 0;
	}
	*out = v;
	*nout = n;
	return 0;
}

int
report_stats(const struct lease_list *l, int64_t now, int states,
    struct ip_stat **out, size_t *nout)
{
	const struct lease **v;
	struct ip_stat *s;
	size_t i, n, ns = 0;

	*out = NULL;
	*nout = 0;
	if (report_select(l, now, states, 1, &v, &n) == -1)
		return -1;
	if (n == 0)
		return 0;
	if ((s = calloc(n, sizeof(*s))) == NULL) {
		free(v);
		return -1;
	}
	for (i = 0; i < n; i++) {
		int64_t d = v[i]->ends - v[i]->starts;

		if (ns == 0 || s[ns - 1].ip != v[i]->ip) {
			s[ns].ip = v[i]->ip;
			ns++;
		}
		s[ns - 1].leases++;
		if (d > 0) {
			if (s[ns - 1].seconds > INT64_MAX - d)
				s[ns - 1].seconds = INT64_MAX;
			else
				s[ns - 1].seconds += d;
		}
	}
	free(v);
	*out = s;
	*nout = ns;
	return 0;
}

static const char *
display_name(const struct lease *le, char *buf, size_t size)
{
	if (le->flags & LEASE_HAS_CLIENT_HOSTNAME)
		lease_vis(buf, size, le->client_hostname,
		    strlen(le->client_hostname), 0);
	else if (le->flags & LEASE_HAS_HOSTNAME)
		lease_vis(buf, size, le->hostname, strlen(le->hostname), 0);
	else
		buf[0] = '\0';
	return buf;
}

void
report_table(FILE *f, const struct lease *const *v, size_t n, int64_t now)
{
	char ip[LEASE_IP_BUFSZ], mac[HEX_BUFSZ], st[LEASE_TIME_BUFSZ];
	char en[LEASE_TIME_BUFSZ], name[VIS_NAME_BUFSZ];
	size_t i;

	fprintf(f, "%-15s  %-17s  %-9s  %-19s  %-19s  %s\n", "IP address",
	    "MAC address", "State", "Starts (UTC)", "Ends (UTC)", "Hostname");
	for (i = 0; i < n; i++) {
		const struct lease *le = v[i];

		lease_format_ip(le->ip, ip, sizeof(ip));
		if (le->hw_len > 0)
			lease_format_hex(le->hw, le->hw_len, mac, sizeof(mac));
		else
			snprintf(mac, sizeof(mac), "-");
		lease_format_time(le->starts, LEASE_TIME_TABLE, st, sizeof(st));
		lease_format_time(le->ends, LEASE_TIME_TABLE, en, sizeof(en));
		display_name(le, name, sizeof(name));
		fprintf(f, "%-15s  %-17s  %-9s  %-19s  %-19s  %s\n", ip, mac,
		    report_state_name(report_state(le, now)), st, en,
		    name[0] ? name : "-");
	}
}

void
report_csv_field(FILE *f, const char *s)
{
	const char *p;

	if (strpbrk(s, ",\"") == NULL) {
		fputs(s, f);
		return;
	}
	fputc('"', f);
	for (p = s; *p; p++) {
		if (*p == '"')
			fputc('"', f);
		fputc(*p, f);
	}
	fputc('"', f);
}

void
report_csv(FILE *f, const struct lease *const *v, size_t n, int64_t now)
{
	char ip[LEASE_IP_BUFSZ], hex[HEX_BUFSZ], t[LEASE_TIME_BUFSZ];
	char name[VIS_NAME_BUFSZ];
	size_t i;

	fputs("ip,mac,state,starts,ends,uid,hostname\n", f);
	for (i = 0; i < n; i++) {
		const struct lease *le = v[i];

		lease_format_ip(le->ip, ip, sizeof(ip));
		fprintf(f, "%s,", ip);
		lease_format_hex(le->hw, le->hw_len, hex, sizeof(hex));
		fprintf(f, "%s,%s,", hex,
		    report_state_name(report_state(le, now)));
		lease_format_time(le->starts, LEASE_TIME_ISO, t, sizeof(t));
		fprintf(f, "%s,", t);
		lease_format_time(le->ends, LEASE_TIME_ISO, t, sizeof(t));
		fprintf(f, "%s,", t);
		lease_format_hex(le->uid, le->uid_len, hex, sizeof(hex));
		fprintf(f, "%s,", hex);
		report_csv_field(f, display_name(le, name, sizeof(name)));
		fputc('\n', f);
	}
}

void
report_stats_table(FILE *f, const struct ip_stat *v, size_t n)
{
	char ip[LEASE_IP_BUFSZ];
	size_t i;

	fprintf(f, "%-15s  %8s  %14s\n", "IP address", "Leases", "Seconds");
	for (i = 0; i < n; i++) {
		lease_format_ip(v[i].ip, ip, sizeof(ip));
		fprintf(f, "%-15s  %8zu  %14lld\n", ip, v[i].leases,
		    (long long)v[i].seconds);
	}
}

void
report_stats_csv(FILE *f, const struct ip_stat *v, size_t n)
{
	char ip[LEASE_IP_BUFSZ];
	size_t i;

	fputs("ip,leases,seconds\n", f);
	for (i = 0; i < n; i++) {
		lease_format_ip(v[i].ip, ip, sizeof(ip));
		fprintf(f, "%s,%zu,%lld\n", ip, v[i].leases,
		    (long long)v[i].seconds);
	}
}
