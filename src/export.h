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
 * export.h: the hosts of dhcpd.conf as hosts(5) lines, for other tools.
 */
#ifndef EXPORT_H
#define EXPORT_H

#include <stddef.h>
#include <stdio.h>

#include "conf.h"

#define EXPORT_NOTE_LEN	640	/* room for two names of 253 bytes */

/* A host, or one of its addresses, that is left out, and why. */
struct export_note {
	size_t	line;		/* of the host's "host" */
	char	msg[EXPORT_NOTE_LEN];
};

struct export_notes {
	struct export_note	*v;	/* in file order */
	size_t			 n;
	size_t			 cap;
};

/*
 * Write "ADDRESS<tab>NAME" for each literal IPv4 fixed address of each host
 * of c that dhcpd gives a name (see conf.h), in file order; a line that
 * has already been written is not written again.  Hosts and addresses
 * left out are added to notes, which must be zeroed.  Returns 0, or -1
 * with errno set if memory runs out or writing to out fails.
 */
int	export_hosts(FILE *out, const struct conf_list *c,
	    struct export_notes *notes);

/*
 * Write "NAME<tab>MAC<tab>ADDRESS<tab>FILE<tab>SERVER" for each host of c
 * that netboots, in file order: the host block's name, its Ethernet
 * address, its first literal IPv4 fixed address, its boot file and its
 * boot server, with "-" for an address or server it does not have.  A
 * host without an Ethernet address, or whose boot file cannot be a TFTP
 * file name, is left out and added to notes.  Returns as export_hosts().
 */
int	export_netboot(FILE *out, const struct conf_list *c,
	    struct export_notes *notes);
void	export_notes_free(struct export_notes *notes);

#endif
