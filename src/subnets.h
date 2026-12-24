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
 * subnets.h: how big each subnet is, and how much of its dynamic range is
 * in use.
 */
#ifndef SUBNETS_H
#define SUBNETS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "conf.h"
#include "lease.h"

/*
 * Counts for one subnet, or summed over a shared network.  Addresses are
 * usable ones: the network and broadcast addresses do not count, except in
 * a /31 or /32.  A fixed address or lease belongs to the first subnet in
 * the file that holds it, as in dhcpd.
 */
struct subnet_stat {
	const struct conf_subnet *s;	/* the subnet; for a total, the first */
	uint32_t	net;		/* network address, masked */
	int		prefix;		/* 0-32, or -1 if the mask is not one */
	uint64_t	size;		/* usable addresses */
	uint64_t	fixed;		/* fixed addresses in it, each once */
	uint64_t	range;		/* in its ranges, each address once */
	uint64_t	leased;		/* active leases in its ranges */
	uint64_t	abandoned;	/* abandoned leases in its ranges */
	uint64_t	free;		/* range - leased - abandoned */
	uint64_t	unused;		/* in no range and no fixed-address */
	uint64_t	outside;	/* active leases outside its ranges */
	size_t		nsubnet;	/* 1, or the subnets in a total */
};

/*
 * One entry per subnet, the subnets of each shared network together and
 * otherwise in file order.  With l NULL the lease counts are 0.  Returns 0,
 * or -1 with errno set if memory runs out.
 */
int	subnets_stats(const struct conf_list *c, const struct lease_list *l,
	    int64_t now, struct subnet_stat **out, size_t *nout);

/* The sum of v[0..n-1], which must be one shared network's subnets. */
void	subnets_total(const struct subnet_stat *v, size_t n,
	    struct subnet_stat *total);

/* Percentage of the range in use, rounded down; -1 if there is no range. */
int	subnets_used(const struct subnet_stat *st);

/* "10.0.0.0/24", or "10.0.0.0/255.0.255.0" for a mask that is no prefix. */
#define SUBNETS_LABEL_BUFSZ	40
void	subnets_label(const struct subnet_stat *st, char *buf, size_t size);

/*
 * Table with a total row under each shared network of two or more subnets,
 * or CSV with one line per subnet.  Without leases, the lease columns show
 * "-" (empty in CSV).  Return 0, or -1 if memory runs out.
 */
int	subnets_table(FILE *f, const struct subnet_stat *v, size_t n,
	    int leases);
void	subnets_csv(FILE *f, const struct subnet_stat *v, size_t n,
	    int leases);

#endif
