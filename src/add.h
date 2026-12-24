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
 * add.h: check a new host's details against dhcpd.conf and the leases,
 * suggest an address, and write the host block into the text.
 *
 * Each check returns 0, or -1 with the reason in why, so that a caller
 * can show it and ask again.
 */
#ifndef ADD_H
#define ADD_H

#include <stddef.h>
#include <stdint.h>

#include "conf.h"
#include "lease.h"

#define ADD_WHY_LEN	(2 * CONF_NAME_MAX + 200)
#define ADD_NTP_MAX	8	/* addresses in option ntp-servers */
#define ADD_OPT_MAX	255	/* DHCP option 12 */

struct add_entry {
	char		name[CONF_NAME_MAX + 1];	/* host NAME */
	uint8_t		hw[6];				/* ethernet address */
	uint32_t	ip;				/* fixed-address */
	char		host_name[ADD_OPT_MAX + 1];	/* host-name, or "" */
	/* option ntp-servers: addresses or names, as they are written. */
	char		ntp[ADD_NTP_MAX][CONF_NAME_MAX + 1];
	size_t		nntp;
};

/* Where the block goes: insert text at off, in subnet. */
struct add_place {
	size_t			 subnet;	/* index in c->subnet */
	size_t			 off;
	int			 newline_before; /* "}" not at line end */
	const char		*after_indent;	/* blanks after the block */
	const struct conf_host	*after;		/* host it follows, or NULL */
	char			 indent[CONF_INDENT_MAX + 1];
	char			 inner[CONF_INDENT_MAX + 1];
	size_t			 line;		/* of "host" in the new text */
};

/* "aa:bb:cc:dd:ee:ff" (or with "-"), one or two hex digits a byte. */
int	add_check_mac(const struct conf_list *c, const char *text,
	    uint8_t hw[6], char *why, size_t whylen);
int	add_check_name(const struct conf_list *c, const char *text,
	    char *why, size_t whylen);
/*
 * What an address is checked against: the file, the leases at a time,
 * and the addresses no host may have beyond what those say: this
 * machine's own.
 */
struct add_ctx {
	const struct conf_list	*c;
	const struct lease_list	*l;		/* or NULL */
	int64_t			 now;
	const uint32_t		*self;
	size_t			 nself;
};

/*
 * The address must be free for the machine with hardware address hw, and
 * in subnet in if that is not NULL.
 */
int	add_check_ip(const struct add_ctx *x, const uint8_t hw[6],
	    const struct conf_subnet *in, const char *text, uint32_t *ip,
	    char *why, size_t whylen);
int	add_check_host_name(const char *text, char *why, size_t whylen);
/*
 * Addresses or host names separated by commas or blanks; "" for none.
 * *names is set if any is a name, which dhcpd looks up when it starts.
 */
int	add_check_ntp(const char *text, char ntp[][CONF_NAME_MAX + 1],
	    size_t *n, int *names, char *why, size_t whylen);

/*
 * The first free address outside the dynamic ranges: in the subnet of
 * near if it has one, or else in the next subnet in the file that has one,
 * starting from the first if near is 0.  Free means usable, not fixed, not
 * leased, not named by an option statement, and not one of self.  Returns
 * 0, or -1 if there is none.
 */
int	add_suggest_ip(const struct add_ctx *x, uint32_t near, uint32_t *ip);
/* The same, in x->c->subnet[subnet] only. */
int	add_suggest_in(const struct add_ctx *x, size_t subnet, uint32_t *ip);
/*
 * How many free addresses x->c->subnet[subnet] has outside its ranges, or
 * -1 if its mask is not a prefix (then none is suggested in it).
 */
int64_t	add_free_count(const struct add_ctx *x, size_t subnet);

/* A host name made from what a client calls itself, or "" if none. */
void	add_name_from(const char *client, char *out, size_t size);

/* The active lease, if any, of a hardware address. */
const struct lease *add_lease_of(const struct lease_list *l, int64_t now,
	    const uint8_t hw[6]);

/*
 * Where a host with address ip goes: after the last host directly in the
 * first subnet that holds ip, or else before that subnet's "}".  Returns 0,
 * or -1 with why set.
 */
int	add_find_place(const char *buf, size_t len, const struct conf_list *c,
	    uint32_t ip, struct add_place *p, char *why, size_t whylen);

/* The host block, indented as p says; malloc'd. */
char	*add_block(const struct add_entry *e, const struct add_place *p);

/* The text with the block in it; malloc'd, with its length in *outlen. */
char	*add_insert(const char *buf, size_t len, const struct add_entry *e,
	    struct add_place *p, size_t *outlen);

#endif
