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
 * report.h: choose lease records and print them.
 */
#ifndef REPORT_H
#define REPORT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "lease.h"

#define REPORT_ACTIVE	0x1
#define REPORT_EXPIRED	0x2	/* expired and abandoned */
#define REPORT_ALL	(REPORT_ACTIVE | REPORT_EXPIRED)

enum lease_state {
	LEASE_STATE_ACTIVE,
	LEASE_STATE_EXPIRED,
	LEASE_STATE_ABANDONED
};

enum lease_state	report_state(const struct lease *le, int64_t now);
const char		*report_state_name(enum lease_state st);

/*
 * The records to show, ordered by address and then file order.  Without
 * history only the last record for each address counts, as in dhcpd; the
 * state filter applies after that.  *out is NULL when nothing is chosen.
 * Returns 0, or -1 if memory runs out.
 */
int	report_select(const struct lease_list *l, int64_t now, int states,
	    int history, const struct lease ***out, size_t *nout);

struct ip_stat {
	uint32_t	ip;
	size_t		leases;
	/* The sum of ends - starts, each negative one as 0. */
	int64_t		seconds;
};

/* Every record in the chosen states, grouped by address. */
int	report_stats(const struct lease_list *l, int64_t now, int states,
	    struct ip_stat **out, size_t *nout);

void	report_table(FILE *f, const struct lease *const *v, size_t n,
	    int64_t now);
void	report_csv(FILE *f, const struct lease *const *v, size_t n,
	    int64_t now);
void	report_stats_table(FILE *f, const struct ip_stat *v, size_t n);
void	report_stats_csv(FILE *f, const struct ip_stat *v, size_t n);

/* One CSV field (RFC 4180): quoted when it holds ',' or '"'. */
void	report_csv_field(FILE *f, const char *s);

#endif
