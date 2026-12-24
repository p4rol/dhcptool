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
 * netboot.h: give a host a boot file and a boot server in dhcpd.conf, or
 * take them away.
 *
 * A host netboots when dhcpd gives its client a "filename", the boot
 * file, which the client fetches with TFTP from "next-server", the boot
 * server.  netboot_apply() takes out the host's own filename and
 * next-server statements and, unless the host is to stop netbooting, adds
 * one of each at the end of its block.  Nothing else in the text changes.
 */
#ifndef NETBOOT_H
#define NETBOOT_H

#include <stddef.h>
#include <stdint.h>

#include "conf.h"

#define NETBOOT_WHY_LEN		192
/* A DHCP reply has 128 bytes for the boot file, with its last 0. */
#define NETBOOT_FILE_MAX	127

/*
 * A boot file to write: printable ASCII without blanks, '"' or '\', at
 * most NETBOOT_FILE_MAX bytes.  Returns 0, or -1 with the reason in why.
 */
int	netboot_check_file(const char *a, char *why, size_t size);

/* A boot server to write: an IPv4 address, not 0.0.0.0 or broadcast. */
int	netboot_check_server(const char *a, uint32_t *ip, char *why,
	    size_t size);

/*
 * The default boot server for host h: this machine's own address (one of
 * self) on the subnet of h's first fixed address, or else of the subnet
 * that h is in.  Returns 0, or -1 if there is none.
 */
int	netboot_default_server(const struct conf_list *c,
	    const struct conf_host *h, const uint32_t *self, size_t nself,
	    uint32_t *ip);

/*
 * The text of buf with host h's own filename and next-server statements
 * taken out, and with file not NULL, "next-server SERVER;" and
 * "filename "FILE";" added at the end of its block: on lines of their own
 * if its "}" starts a line, else before the "}".  A statement alone on its
 * line goes with the line.  malloc'd, its length in *outlen; NULL if
 * memory runs out, or h has more own statements than conf.c keeps.
 */
char	*netboot_apply(const char *buf, size_t len, const struct conf_host *h,
	    const char *file, const char *server, size_t *outlen);

/*
 * The new file nc against the old c, after netboot_apply() on host which:
 * no problems, every host the same and in order, and only that host's
 * boot file and boot server changed, as asked (file NULL: none of its
 * own).  Returns NULL, or what is wrong.
 */
const char *netboot_verify(const struct conf_list *c, size_t which,
	    const struct conf_list *nc, const char *file, const char *server);

#endif
