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
 * conf.h: read the host declarations in an OpenBSD dhcpd.conf(5) file.
 *
 * The reader follows the tokens of dhcpd's own lexer (conflex.c), not the
 * lines: a host block may sit on one line or spread over several, and
 * comments may follow any token.  It reads "host NAME { ... }" blocks,
 * "subnet NET netmask MASK { ... }" blocks with their ranges, and which
 * subnets share a "shared-network".  "option host-name" and
 * "use-host-decl-names" are followed through the blocks as dhcpd follows
 * them, to know the name each host is given; "filename" and "next-server"
 * are followed in the same way, for netboot.  Everything else is skipped,
 * but its braces still count.
 */
#ifndef CONF_H
#define CONF_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "lease.h"

#define CONF_NAME_MAX	253	/* a DNS name */
#define CONF_DEPTH_MAX	64	/* blocks inside blocks */
#define CONF_ADDR_MAX	64	/* addresses in one fixed-address */
#define CONF_INDENT_MAX	32	/* leading blanks kept for a line */
#define CONF_NTP_TEXT	128	/* option ntp-servers values kept */

/* Where a host's option host-name comes from, as dhcpd decides it. */
#define CONF_HN_NONE	0	/* nowhere: the client is given no name */
#define CONF_HN_OPTION	1	/* its own option host-name */
#define CONF_HN_SCOPE	2	/* option host-name in a block around it */
#define CONF_HN_DECL	3	/* use-host-decl-names: the host's name */

#define CONF_FILE_MAX	255	/* bytes of a filename kept */
#define CONF_BOOT_STMTS	8	/* own filename and next-server kept */

/* Where a host's filename or next-server comes from. */
#define CONF_BOOT_NONE	0	/* nowhere */
#define CONF_BOOT_OWN	1	/* a statement in its host block */
#define CONF_BOOT_SCOPE	2	/* a statement in a block around it */

/* Where a filename outside every host block is. */
#define CONF_SCOPE_TOP		0	/* outside every block */
#define CONF_SCOPE_SUBNET	1
#define CONF_SCOPE_SHARED	2	/* shared-network */
#define CONF_SCOPE_GROUP	3	/* group, or another block */

/* A statement in the text: its first token to just after its ";". */
struct conf_span {
	size_t	off;
	size_t	end;
	size_t	line;
};

struct conf_addr {
	uint32_t	ip;		/* host byte order, when name is "" */
	char		name[CONF_NAME_MAX + 1];	/* a DNS name, or "" */
};

struct conf_host {
	char		 name[CONF_NAME_MAX + 1];
	size_t		 line;		/* line of "host" */
	char		 hw_type[LEASE_HWTYPE_MAX + 1];	/* "" if none */
	size_t		 hw_len;	/* 0 if hw_name holds an ethers name */
	uint8_t		 hw[LEASE_HW_MAX];
	char		 hw_name[CONF_NAME_MAX + 1];	/* ethers name or "" */
	struct conf_addr *addr;		/* the fixed-address list, in order */
	size_t		 naddr;
	int		 client_id;	/* has option dhcp-client-identifier */

	/*
	 * The name dhcpd gives the client in option host-name, and where it
	 * comes from (CONF_HN_*).  When it comes from somewhere but cannot be
	 * used as a hosts(5) name, host_name is "" and host_name_bad says why,
	 * to follow "its host-name ".
	 */
	char		 host_name[CONF_NAME_MAX + 1];
	int		 host_name_from;
	const char	*host_name_bad;	/* a static string, or NULL */

	/*
	 * Netboot: the boot file in "filename" and the boot server in
	 * "next-server", each with where it comes from (CONF_BOOT_*) and the
	 * line of the statement.  The last statement counts, as in dhcpd.
	 * filename is as dhcpd reads it, cut at CONF_FILE_MAX bytes;
	 * filename_bad says why it cannot be used as a TFTP file name, or is
	 * NULL.  next_server is the word as written: an address or a name.
	 */
	char		 filename[CONF_FILE_MAX + 1];
	int		 filename_from;
	size_t		 filename_line;
	const char	*filename_bad;	/* a static string, or NULL */
	char		 next_server[CONF_NAME_MAX + 1];
	int		 next_server_from;
	size_t		 next_server_line;
	/* Its own filename and next-server statements, to replace them. */
	struct conf_span boot_stmt[CONF_BOOT_STMTS];
	size_t		 nboot_stmt;	/* how many, kept or not */

	/* Where it is in the text, to add a host after it or remove it. */
	size_t		 start_off;	/* its "host" */
	size_t		 end_off;	/* just after its "}" */
	/* The index + 1 of the subnet it is directly in, or 0. */
	size_t		 in_subnet;
	char		 indent[CONF_INDENT_MAX + 1];	/* before "host" */
	char		 inner[CONF_INDENT_MAX + 1];	/* before statements */
	int		 has_inner;	/* inner is known */
};

/* "range [dynamic-bootp] LOW [HIGH];" in a subnet block. */
struct conf_range {
	uint32_t	low;		/* low <= high, whichever order given */
	uint32_t	high;
	size_t		line;
};

/* "subnet NET netmask MASK { ... }". */
struct conf_subnet {
	uint32_t		 net;	/* as written; dhcpd masks it */
	uint32_t		 mask;
	size_t			 line;
	unsigned int		 share;	/* shared network: same id, same one */
	/* The shared-network block around it, if any: name and line. */
	char			 share_name[CONF_NAME_MAX + 1];
	size_t			 share_line;
	struct conf_range	*range;
	size_t			 nrange;
	size_t			 range_cap;
	int			 has_ntp;	/* ntp-servers directly in it */
	int			 share_ntp;	/* or in its shared-network */
	/* Their values as written, "a, b"; cut to fit. */
	char			 ntp[CONF_NTP_TEXT];
	char			 share_ntp_text[CONF_NTP_TEXT];

	/* Where it is in the text, for adding a host to it. */
	size_t			 close_off;	/* its "}" */
	int			 close_alone;	/* "}" is first on its line */
	size_t			 close_line_off; /* start of that line */
	int			 closed;	/* its "}" was found */
	/* The blanks before "subnet", and before its statements. */
	char			 indent[CONF_INDENT_MAX + 1];
	char			 body[CONF_INDENT_MAX + 1];
	int			 has_body;	/* body is known */
};

/* A filename outside every host block, which reaches many clients. */
struct conf_boot_scope {
	size_t		line;		/* of the filename statement */
	int		kind;		/* CONF_SCOPE_* */
	size_t		block_line;	/* of the block's "{", or 0 */
	size_t		subnet;		/* index in subnet[], for SUBNET */
	char		share_name[CONF_NAME_MAX + 1];	/* for SHARED */
	char		filename[CONF_FILE_MAX + 1];
};

struct conf_list {
	struct conf_host	*v;	/* in file order */
	size_t			 n;
	size_t			 cap;
	struct conf_subnet	*subnet;	/* in file order */
	size_t			 nsubnet;
	size_t			 subnet_cap;
	/* Addresses in option, next-server and server-identifier statements. */
	uint32_t		*option_ip;
	size_t			 noption_ip;
	size_t			 option_ip_cap;
	int			 ntp_global;	/* ntp-servers outside blocks */
	char			 ntp_global_text[CONF_NTP_TEXT];
	struct conf_boot_scope	*boot_scope;	/* in file order */
	size_t			 nboot_scope;
	size_t			 boot_scope_cap;
	struct lease_problem	 problems[LEASE_PROBLEMS_MAX];
	size_t			 nproblems;	/* stored in problems[] */
	size_t			 problems_total;	/* with unstored ones */
};

/*
 * Parse len bytes of dhcpd.conf text into c, which must be zeroed.  A host
 * that cannot be read is left out and described in c->problems; parsing
 * continues after it.  Returns 0, or -1 with errno set if memory runs out
 * (c then holds what was read so far and must still be freed).
 */
int	conf_parse(const char *buf, size_t len, struct conf_list *c);
void	conf_list_free(struct conf_list *c);

/* Does a host directly in s get NTP servers from the file? */
int	conf_subnet_has_ntp(const struct conf_list *c,
	    const struct conf_subnet *s);

/*
 * The NTP servers a host directly in s gets, as written, and where from:
 * "subnet", "shared network" or "file", the nearest that has some, as in
 * dhcpd.  NULL if none.
 */
const char *conf_subnet_ntp(const struct conf_list *c,
	    const struct conf_subnet *s, const char **from);

/*
 * Do two texts hold the same tokens, as dhcpd reads them?  Blanks, line
 * breaks and comments are not compared.
 */
int	conf_same_tokens(const char *a, size_t alen, const char *b,
	    size_t blen);

/* Write one host block that conf_parse reads back.  Returns 0 or -1. */
int	conf_write_host(FILE *f, const struct conf_host *h);

/* Hosts equal in name, hardware and addresses. */
int	conf_host_equal(const struct conf_host *a, const struct conf_host *b);

/* The hardware address as "aa:bb:..." or the ethers name; "" if none. */
#define CONF_HW_BUFSZ	(CONF_NAME_MAX + 1)
void	conf_format_hw(const struct conf_host *h, char *buf, size_t size);

#endif
