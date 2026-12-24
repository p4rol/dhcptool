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
 * check.h: find mistakes in dhcpd.conf, and conflicts between it and the
 * leases dhcpd has handed out.
 */
#ifndef CHECK_H
#define CHECK_H

#include <stddef.h>
#include <stdint.h>

#include "conf.h"
#include "lease.h"

#define CHECK_MSG_LEN	(3 * CONF_NAME_MAX + 256)

struct finding {
	size_t	line;		/* in dhcpd.conf */
	size_t	seq;		/* order found, for a stable sort */
	char	msg[CHECK_MSG_LEN];
};

struct findings {
	struct finding	*v;	/* by line, then in the order found */
	size_t		 n;
	size_t		 cap;
};

#define CHECK_FULL_DEFAULT	90	/* percent of a range in use */

/*
 * Check the hosts and subnets in c and, if l is not NULL, the leases in l
 * that are active at now; leases_name names l's file in messages.  With
 * leases, a shared network whose ranges are at least full_percent in use
 * is reported (0 turns that off).  f must be zeroed.  Returns 0, or -1 with
 * errno set if memory runs out.
 */
int	check_run(const struct conf_list *c, const struct lease_list *l,
	    const char *leases_name, int64_t now, int full_percent,
	    struct findings *f);

/*
 * The boot file of each host that netboots, against the directory that
 * tftpd serves, root: it must be there, be a file, and be readable by
 * everyone, as tftpd sends no other files.  The findings join f, which
 * stays in line order.  Returns 0, or -1 with errno set if memory runs out.
 */
int	check_tftp(const struct conf_list *c, const char *root,
	    struct findings *f);
void	check_free(struct findings *f);

#endif
