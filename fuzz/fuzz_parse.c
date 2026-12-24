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
 * Fuzz the lease reader.  For any input:
 *  - problems and records point at lines that exist, in order;
 *  - every record kept is within the limits of struct lease;
 *  - writing the records in dhcpd's format and reading them back gives the
 *    same records and no problems.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static void
require(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_parse: %s\n", what);
		abort();
	}
}

static int
terminated(const char *s, size_t size)
{
	return memchr(s, '\0', size) != NULL;
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct lease_list *l, *r;
	size_t i, lines = 0, prev = 0;
	char *buf = NULL;
	size_t len = 0;
	FILE *f;

	for (i = 0; i < size; i++)
		if (data[i] == '\n')
			lines++;
	if (size > 0 && data[size - 1] != '\n')
		lines++;

	if ((l = calloc(1, sizeof(*l))) == NULL)
		return 0;
	if (lease_parse((const char *)data, size, l) == -1) {
		lease_list_free(l);
		free(l);
		return 0;
	}

	require(l->nproblems <= LEASE_PROBLEMS_MAX, "too many problems kept");
	require(l->nproblems == (l->problems_total < LEASE_PROBLEMS_MAX ?
	    l->problems_total : LEASE_PROBLEMS_MAX), "problem count");
	for (i = 0; i < l->nproblems; i++) {
		require(l->problems[i].line >= 1 &&
		    l->problems[i].line <= lines, "problem line out of range");
		require(terminated(l->problems[i].msg,
		    sizeof(l->problems[i].msg)), "problem not terminated");
		require(l->problems[i].msg[0] != '\0', "empty problem");
	}
	for (i = 0; i < l->n; i++) {
		const struct lease *le = &l->v[i];

		require(le->line >= 1 && le->line <= lines, "record line");
		require(le->line > prev, "records out of file order");
		prev = le->line;
		require(le->hw_len <= LEASE_HW_MAX, "hw_len");
		require((le->hw_len == 0) == (le->hw_type[0] == '\0'),
		    "hardware type without address");
		require(terminated(le->hw_type, sizeof(le->hw_type)),
		    "hw_type");
		require(le->uid_len <= LEASE_UID_MAX, "uid_len");
		require(terminated(le->client_hostname,
		    sizeof(le->client_hostname)), "client_hostname");
		require(terminated(le->hostname, sizeof(le->hostname)),
		    "hostname");
		require(le->starts >= LEASE_TIME_MIN &&
		    le->starts <= LEASE_TIME_MAX, "starts out of range");
		require(le->ends >= LEASE_TIME_MIN &&
		    le->ends <= LEASE_TIME_MAX, "ends out of range");
		require((le->flags & ~0x1fu) == 0, "unknown flag");
	}

	/* Round trip through dhcpd's format. */
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	for (i = 0; i < l->n; i++)
		require(lease_write(f, &l->v[i]) == 0, "write failed");
	require(fclose(f) == 0, "close failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(lease_parse(buf, len, r) == 0, "re-read failed");
	if (r->problems_total != 0)
		fprintf(stderr, "re-read problem: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "re-read has problems");
	require(r->n == l->n, "re-read record count differs");
	for (i = 0; i < l->n; i++)
		require(lease_equal(&l->v[i], &r->v[i]),
		    "re-read record differs");

	free(buf);
	lease_list_free(r);
	free(r);
	lease_list_free(l);
	free(l);
	return 0;
}
