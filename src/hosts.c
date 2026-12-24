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
 * hosts.c: order host declarations and print them.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "hosts.h"
#include "report.h"

static int
lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* ASCII only, so the order does not depend on the locale. */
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
first_ip(const struct conf_host *h, uint32_t *ip)
{
	size_t i;

	for (i = 0; i < h->naddr; i++)
		if (h->addr[i].name[0] == '\0') {
			*ip = h->addr[i].ip;
			return 1;
		}
	return 0;
}

static int
by_name(const void *a, const void *b)
{
	const struct conf_host *x = *(const struct conf_host *const *)a;
	const struct conf_host *y = *(const struct conf_host *const *)b;
	int r;

	if ((r = casecmp(x->name, y->name)) != 0)
		return r;
	if ((r = strcmp(x->name, y->name)) != 0)
		return r;
	if (x->line != y->line)
		return x->line < y->line ? -1 : 1;
	return 0;
}

static int
by_ip(const void *a, const void *b)
{
	const struct conf_host *x = *(const struct conf_host *const *)a;
	const struct conf_host *y = *(const struct conf_host *const *)b;
	uint32_t ix = 0, iy = 0;
	int hx = first_ip(x, &ix), hy = first_ip(y, &iy);

	if (hx != hy)
		return hx ? -1 : 1;
	if (ix != iy)
		return ix < iy ? -1 : 1;
	return by_name(a, b);
}

int
hosts_sort(const struct conf_list *c, int order,
    const struct conf_host ***out, size_t *nout)
{
	const struct conf_host **v;
	size_t i;

	*out = NULL;
	*nout = 0;
	if (c->n == 0)
		return 0;
	if (c->n > SIZE_MAX / sizeof(*v)) {
		errno = ENOMEM;
		return -1;
	}
	if ((v = malloc(c->n * sizeof(*v))) == NULL)
		return -1;
	for (i = 0; i < c->n; i++)
		v[i] = &c->v[i];
	qsort(v, c->n, sizeof(*v), order == HOSTS_BY_IP ? by_ip : by_name);
	*out = v;
	*nout = c->n;
	return 0;
}

/* The addresses, separated by ","; malloc'd. */
static char *
addr_text(const struct conf_host *h)
{
	char ip[LEASE_IP_BUFSZ], *s;
	size_t i, w = 0, cap = 1;

	for (i = 0; i < h->naddr; i++)
		cap += (h->addr[i].name[0] ? strlen(h->addr[i].name) :
		    LEASE_IP_BUFSZ) + 1;
	if ((s = malloc(cap)) == NULL)
		return NULL;
	s[0] = '\0';
	for (i = 0; i < h->naddr; i++) {
		const char *a = h->addr[i].name;

		if (a[0] == '\0') {
			lease_format_ip(h->addr[i].ip, ip, sizeof(ip));
			a = ip;
		}
		w += (size_t)snprintf(s + w, cap - w, "%s%s", i ? "," : "", a);
	}
	return s;
}

static void
free_texts(char **t, size_t n)
{
	size_t i;

	if (t == NULL)
		return;
	for (i = 0; i < n; i++)
		free(t[i]);
	free(t);
}

static char **
addr_texts(const struct conf_host *const *v, size_t n)
{
	char **t;
	size_t i;

	if ((t = calloc(n ? n : 1, sizeof(*t))) == NULL)
		return NULL;
	for (i = 0; i < n; i++)
		if ((t[i] = addr_text(v[i])) == NULL) {
			free_texts(t, i);
			return NULL;
		}
	return t;
}

int
hosts_table(FILE *f, const struct conf_host *const *v, size_t n)
{
	char hw[CONF_HW_BUFSZ], **addrs;
	size_t i, wn = strlen("Hostname"), wa = strlen("IP address");

	if ((addrs = addr_texts(v, n)) == NULL)
		return -1;
	for (i = 0; i < n; i++) {
		if (strlen(v[i]->name) > wn)
			wn = strlen(v[i]->name);
		if (strlen(addrs[i]) > wa)
			wa = strlen(addrs[i]);
	}
	fprintf(f, "%-*s  %-*s  %s\n", (int)wn, "Hostname", (int)wa,
	    "IP address", "MAC address");
	for (i = 0; i < n; i++) {
		conf_format_hw(v[i], hw, sizeof(hw));
		fprintf(f, "%-*s  %-*s  %s\n", (int)wn, v[i]->name, (int)wa,
		    addrs[i][0] ? addrs[i] : "-", hw[0] ? hw : "-");
	}
	free_texts(addrs, n);
	return 0;
}

int
hosts_csv(FILE *f, const struct conf_host *const *v, size_t n)
{
	char hw[CONF_HW_BUFSZ], **addrs;
	size_t i;

	if ((addrs = addr_texts(v, n)) == NULL)
		return -1;
	fputs("hostname,ip,mac\n", f);
	for (i = 0; i < n; i++) {
		conf_format_hw(v[i], hw, sizeof(hw));
		report_csv_field(f, v[i]->name);
		fputc(',', f);
		report_csv_field(f, addrs[i]);
		fputc(',', f);
		report_csv_field(f, hw);
		fputc('\n', f);
	}
	free_texts(addrs, n);
	return 0;
}

#define BOOT_TEXT	(4 * CONF_FILE_MAX + 1)

/*
 * The boot file, vis-encoded with a space as \040 so that a column stays
 * one word, or none if the host has none.
 */
static void
boot_file(const struct conf_host *h, char *buf, const char *none)
{
	if (h->filename_from == CONF_BOOT_NONE)
		snprintf(buf, BOOT_TEXT, "%s", none);
	else
		lease_vis(buf, BOOT_TEXT, h->filename, strlen(h->filename), 0);
}

static const char *
boot_server(const struct conf_host *h, const char *none)
{
	return h->next_server_from == CONF_BOOT_NONE ? none : h->next_server;
}

int
hosts_boot_table(FILE *f, const struct conf_host *const *v, size_t n)
{
	char hw[CONF_HW_BUFSZ], file[BOOT_TEXT], **addrs;
	size_t i, wn = strlen("Hostname"), wa = strlen("IP address");
	size_t wh = strlen("MAC address"), wf = strlen("Boot file");

	if ((addrs = addr_texts(v, n)) == NULL)
		return -1;
	for (i = 0; i < n; i++) {
		conf_format_hw(v[i], hw, sizeof(hw));
		boot_file(v[i], file, "-");
		if (strlen(v[i]->name) > wn)
			wn = strlen(v[i]->name);
		if (strlen(addrs[i]) > wa)
			wa = strlen(addrs[i]);
		if (strlen(hw) > wh)
			wh = strlen(hw);
		if (strlen(file) > wf)
			wf = strlen(file);
	}
	fprintf(f, "%-*s  %-*s  %-*s  %-*s  %s\n", (int)wn, "Hostname",
	    (int)wa, "IP address", (int)wh, "MAC address", (int)wf,
	    "Boot file", "Boot server");
	for (i = 0; i < n; i++) {
		conf_format_hw(v[i], hw, sizeof(hw));
		boot_file(v[i], file, "-");
		fprintf(f, "%-*s  %-*s  %-*s  %-*s  %s\n", (int)wn, v[i]->name,
		    (int)wa, addrs[i][0] ? addrs[i] : "-", (int)wh,
		    hw[0] ? hw : "-", (int)wf, file, boot_server(v[i], "-"));
	}
	free_texts(addrs, n);
	return 0;
}

int
hosts_boot_csv(FILE *f, const struct conf_host *const *v, size_t n)
{
	char hw[CONF_HW_BUFSZ], file[BOOT_TEXT], **addrs;
	size_t i;

	if ((addrs = addr_texts(v, n)) == NULL)
		return -1;
	fputs("hostname,ip,mac,filename,next_server\n", f);
	for (i = 0; i < n; i++) {
		conf_format_hw(v[i], hw, sizeof(hw));
		boot_file(v[i], file, "");
		report_csv_field(f, v[i]->name);
		fputc(',', f);
		report_csv_field(f, addrs[i]);
		fputc(',', f);
		report_csv_field(f, hw);
		fputc(',', f);
		report_csv_field(f, file);
		fputc(',', f);
		report_csv_field(f, boot_server(v[i], ""));
		fputc('\n', f);
	}
	free_texts(addrs, n);
	return 0;
}
