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
 * lease.h: read and write OpenBSD dhcpd(8) lease files.
 *
 * The format is the one dhcpd's write_lease() produces: one "lease A.B.C.D {"
 * line, one statement per line, and a closing "}".  Records are kept in file
 * order; a later record for the same address supersedes an earlier one, as
 * when dhcpd reads the file back.
 */
#ifndef LEASE_H
#define LEASE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define LEASE_HW_MAX		16	/* dhcpd's struct hardware haddr */
#define LEASE_HWTYPE_MAX	15
#define LEASE_UID_MAX		255	/* DHCP option 61 */
#define LEASE_NAME_MAX		255	/* DHCP option 12 */
#define LEASE_PROBLEMS_MAX	100
#define LEASE_PROBLEM_LEN	160

/*
 * Seconds since the epoch, UTC, of 0000-01-01 00:00:00 and
 * 9999-12-31 23:59:59.
 */
#define LEASE_TIME_MIN		(-62167219200LL)
#define LEASE_TIME_MAX		253402300799LL

#define LEASE_ABANDONED			0x01
#define LEASE_BOOTP			0x02
#define LEASE_HAS_CLIENT_HOSTNAME	0x04
#define LEASE_HAS_HOSTNAME		0x08
#define LEASE_HAS_TIMESTAMP		0x10

struct lease {
	uint32_t	ip;		/* host byte order */
	int64_t		starts;		/* seconds since the epoch, UTC */
	int64_t		ends;
	int64_t		timestamp;
	unsigned int	flags;
	size_t		line;		/* line of "lease ... {" */
	char		hw_type[LEASE_HWTYPE_MAX + 1];	/* "" if none */
	size_t		hw_len;
	uint8_t		hw[LEASE_HW_MAX];
	size_t		uid_len;
	uint8_t		uid[LEASE_UID_MAX];
	char		client_hostname[LEASE_NAME_MAX + 1];
	char		hostname[LEASE_NAME_MAX + 1];
};

struct lease_problem {
	size_t	line;
	char	msg[LEASE_PROBLEM_LEN];
};

struct lease_list {
	struct lease		*v;
	size_t			 n;
	size_t			 cap;
	struct lease_problem	 problems[LEASE_PROBLEMS_MAX];
	size_t			 nproblems;	/* stored in problems[] */
	size_t			 problems_total;	/* with unstored ones */
};

/*
 * Parse len bytes of lease file text into l, which must be zeroed.  A record
 * that cannot be read is left out and described in l->problems; parsing
 * continues with the next record.  Returns 0, or -1 with errno set if memory
 * runs out (l then holds what was read so far and must still be freed).
 */
int	lease_parse(const char *buf, size_t len, struct lease_list *l);
void	lease_list_free(struct lease_list *l);

/* Write one record in dhcpd's own format.  Returns 0, or -1 on error. */
int	lease_write(FILE *f, const struct lease *le);

/* Records equal in every field except the line they came from. */
int	lease_equal(const struct lease *a, const struct lease *b);

/* "W YYYY/MM/DD HH:MM:SS", optionally followed by " UTC". Returns 0 or -1. */
int	lease_parse_time(const char *s, size_t n, int64_t *t);

#define LEASE_TIME_DHCPD	0	/* "4 2026/01/01 00:00:00 UTC" */
#define LEASE_TIME_TABLE	1	/* "2026-01-01 00:00:00" */
#define LEASE_TIME_ISO		2	/* "2026-01-01T00:00:00Z" */
#define LEASE_TIME_BUFSZ	32
void	lease_format_time(int64_t t, int style, char *buf, size_t size);

#define LEASE_IP_BUFSZ		16
void	lease_format_ip(uint32_t ip, char *buf, size_t size);

/* Four decimal parts of 1-3 digits, each at most 255.  Returns 0 or -1. */
int	lease_parse_ip(const char *s, size_t n, uint32_t *ip);

/*
 * Colon-separated groups of one or two hex digits, 1 to max bytes, into v.
 * Returns 0, or -1 with *len set to 0.
 */
int	lease_parse_hex(const char *s, size_t n, uint8_t *v, size_t max,
	    size_t *len);

/* Lower-case hex bytes separated by colons; size of 3 * n is enough. */
void	lease_format_hex(const uint8_t *v, size_t n, char *buf, size_t size);

/*
 * Copy n bytes of src into dst so that the result is printable ASCII
 * without spaces: '\\' becomes "\\\\", bytes outside 0x21-0x7e become "\ooo".
 * With LEASE_VIS_SPACE, a space stays a space.  Always NUL-terminates when
 * size > 0.  Returns the length the full encoding needs, as strlcpy(3) does;
 * 4 * n + 1 bytes is always enough.
 */
#define LEASE_VIS_SPACE		0x1
size_t	lease_vis(char *dst, size_t size, const char *src, size_t n,
	    unsigned int flags);

#endif
