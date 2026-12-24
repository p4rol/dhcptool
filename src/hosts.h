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
 * hosts.h: order host declarations and print them.
 */
#ifndef HOSTS_H
#define HOSTS_H

#include <stddef.h>
#include <stdio.h>

#include "conf.h"

#define HOSTS_BY_NAME	0	/* host name, ignoring case */
#define HOSTS_BY_IP	1	/* first IP address; hosts without one last */

/*
 * The hosts of c in the given order; ties go by file order.  *out is NULL
 * when there are none.  Returns 0, or -1 if memory runs out.
 */
int	hosts_sort(const struct conf_list *c, int order,
	    const struct conf_host ***out, size_t *nout);

/* Table or CSV.  Return 0, or -1 if memory runs out. */
int	hosts_table(FILE *f, const struct conf_host *const *v, size_t n);
int	hosts_csv(FILE *f, const struct conf_host *const *v, size_t n);

/*
 * The same with two more columns, the boot file and the boot server, for
 * hosts that netboot.  The boot file is vis-encoded.
 */
int	hosts_boot_table(FILE *f, const struct conf_host *const *v, size_t n);
int	hosts_boot_csv(FILE *f, const struct conf_host *const *v, size_t n);

#endif
