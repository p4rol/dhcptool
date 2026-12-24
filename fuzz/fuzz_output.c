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
 * Fuzz the reports.  For any input and every choice of states and history:
 *  - the table and CSV hold printable ASCII only, one line per record;
 *  - the CSV reads back (RFC 4180) as 7 fields per row, with the address
 *    and hostname fields unchanged;
 *  - the statistics count every chosen record exactly once.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"
#include "report.h"

#define NOW	1767225600LL	/* 2026-01-01 00:00:00 UTC */
#define NFIELDS	7

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static void
require(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_output: %s\n", what);
		abort();
	}
}

static size_t
check_text(const char *s, size_t len)
{
	size_t i, lines = 0;

	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];

		if (c == '\n')
			lines++;
		else
			require(c >= 0x20 && c < 0x7f, "unprintable output");
	}
	require(len == 0 || s[len - 1] == '\n', "unterminated line");
	return lines;
}

/*
 * Read one CSV field at *p into out (size bytes).  Returns the character
 * after it: ',' or '\n'.
 */
static char
csv_field(const char **p, char *out, size_t size)
{
	const char *s = *p;
	size_t o = 0;

	if (*s == '"') {
		s++;
		for (;;) {
			require(*s != '\0', "unterminated quoted field");
			if (*s == '"') {
				if (s[1] == '"') {
					s++;
				} else {
					s++;
					break;
				}
			}
			require(o + 1 < size, "field too long");
			out[o++] = *s++;
		}
	} else {
		while (*s != ',' && *s != '\n') {
			require(*s != '\0' && *s != '"', "bad unquoted field");
			require(o + 1 < size, "field too long");
			out[o++] = *s++;
		}
	}
	out[o] = '\0';
	require(*s == ',' || *s == '\n', "junk after field");
	*p = s + 1;
	return s[0];
}

static void
check_csv(const char *csv, const struct lease *const *v, size_t n)
{
	const char *p = strchr(csv, '\n');
	char field[4 * LEASE_NAME_MAX + 8], want[4 * LEASE_NAME_MAX + 1];
	size_t i;
	int k;

	require(p != NULL, "no CSV header");
	p++;
	for (i = 0; i < n; i++) {
		const struct lease *le = v[i];

		for (k = 0; k < NFIELDS; k++) {
			char end = csv_field(&p, field, sizeof(field));

			require(end == (k == NFIELDS - 1 ? '\n' : ','),
			    "wrong number of CSV fields");
			if (k == 0) {
				lease_format_ip(le->ip, want, sizeof(want));
				require(strcmp(field, want) == 0,
				    "CSV address");
			} else if (k == NFIELDS - 1) {
				const char *h =
				    le->flags & LEASE_HAS_CLIENT_HOSTNAME ?
				    le->client_hostname :
				    le->flags & LEASE_HAS_HOSTNAME ?
				    le->hostname : "";

				lease_vis(want, sizeof(want), h, strlen(h), 0);
				require(strcmp(field, want) == 0,
				    "CSV hostname");
			}
		}
	}
	require(*p == '\0', "extra CSV rows");
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct lease_list *l;
	int states, history;

	if ((l = calloc(1, sizeof(*l))) == NULL)
		return 0;
	if (lease_parse((const char *)data, size, l) == -1)
		goto out;

	for (states = 1; states <= REPORT_ALL; states++) {
		size_t chosen_history = 0;

		for (history = 0; history <= 1; history++) {
			const struct lease **v;
			size_t n, len = 0;
			char *buf = NULL;
			FILE *f;

			if (report_select(l, NOW, states, history, &v,
			    &n) == -1)
				goto out;
			if (history)
				chosen_history = n;

			if ((f = open_memstream(&buf, &len)) == NULL)
				abort();
			report_table(f, v, n, NOW);
			require(fclose(f) == 0, "close");
			require(check_text(buf, len) == n + 1, "table lines");
			free(buf);

			buf = NULL;
			if ((f = open_memstream(&buf, &len)) == NULL)
				abort();
			report_csv(f, v, n, NOW);
			require(fclose(f) == 0, "close");
			require(check_text(buf, len) == n + 1, "CSV lines");
			check_csv(buf, v, n);
			free(buf);
			free(v);
		}

		{
			struct ip_stat *s;
			size_t ns, i, total = 0, len = 0;
			char *buf = NULL;
			FILE *f;

			if (report_stats(l, NOW, states, &s, &ns) == -1)
				goto out;
			for (i = 0; i < ns; i++) {
				require(s[i].leases > 0,
				    "empty statistics row");
				require(s[i].seconds >= 0, "negative seconds");
				require(i == 0 || s[i - 1].ip < s[i].ip,
				    "statistics out of order");
				total += s[i].leases;
			}
			require(total == chosen_history, "statistics count");
			if ((f = open_memstream(&buf, &len)) == NULL)
				abort();
			report_stats_table(f, s, ns);
			report_stats_csv(f, s, ns);
			require(fclose(f) == 0, "close");
			require(check_text(buf, len) == 2 * (ns + 1),
			    "statistics lines");
			free(buf);
			free(s);
		}
	}
out:
	lease_list_free(l);
	free(l);
	return 0;
}
