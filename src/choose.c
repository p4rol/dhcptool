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
 * choose.c: choose a host of dhcpd.conf, as remove and netboot do.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "choose.h"
#include "conf.h"
#include "dhcptool.h"
#include "hosts.h"
#include "lease.h"
#include "remove.h"

#define MATCH_MAX	64

void
choose_refused(const char *why)
{
	printf("  Not accepted: %s.\n", why);
}

static void
host_line(size_t n, const struct conf_host *h)
{
	char ip[LEASE_IP_BUFSZ], hw[CONF_HW_BUFSZ];
	const char *a = "-";

	if (h->naddr > 0) {
		if (h->addr[0].name[0] != '\0')
			a = h->addr[0].name;
		else {
			lease_format_ip(h->addr[0].ip, ip, sizeof(ip));
			a = ip;
		}
	}
	conf_format_hw(h, hw, sizeof(hw));
	printf("  %3zu  %-20s %-15s%s %s\n", n, h->name, a,
	    h->naddr > 1 ? "+" : " ", hw[0] ? hw : "-");
}

const struct conf_host *
choose_host(const struct conf_list *c, const char *given)
{
	const struct conf_host **v, *match[MATCH_MAX];
	const char *a = given;
	char why[CONF_NAME_MAX + 64], q[64];
	size_t n, i, k;

	if (hosts_sort(c, HOSTS_BY_NAME, &v, &n) == -1)
		die("%s", strerror(errno));
	if (given == NULL) {
		printf("Hosts:\n\n");
		for (i = 0; i < n; i++)
			host_line(i + 1, v[i]);
		putchar('\n');
	}
	for (;;) {
		if (a == NULL && (a = ask("Which host (number, name, MAC or "
		    "address)", NULL)) == NULL)
			stopped();
		if (given == NULL && (k = answer_number(a, n)) != 0) {
			const struct conf_host *h = v[k - 1];

			free(v);
			return h;
		}
		k = remove_match(c, a, match, MATCH_MAX);
		if (k == 1) {
			free(v);
			return match[0];
		}
		if (k > 1)
			break;
		if (given == NULL && a[0] != '\0' &&
		    strspn(a, "0123456789") == strlen(a))
			snprintf(why, sizeof(why), "there is no host number "
			    "%.*s: the list goes from 1 to %zu", 20, a, n);
		else
			snprintf(why, sizeof(why), "no host has the name, MAC "
			    "or address \"%.*s\"", CONF_NAME_MAX, a);
		choose_refused(why);
		a = NULL;
	}

	/* Several match, such as hosts that share a MAC address. */
	if (k > MATCH_MAX)
		k = MATCH_MAX;
	printf("\n%zu hosts match:\n\n", k);
	for (i = 0; i < k; i++)
		host_line(i + 1, match[i]);
	putchar('\n');
	snprintf(q, sizeof(q), "Which of them, 1 to %zu", k);
	for (;;) {
		size_t m;

		if ((a = ask(q, NULL)) == NULL)
			stopped();
		if ((m = answer_number(a, k)) != 0) {
			free(v);
			return match[m - 1];
		}
		choose_refused("give the number at the start of a line above");
	}
}
