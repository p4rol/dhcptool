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
 * save.h: replace dhcpd.conf safely, for the commands that change it.
 *
 * save_open() runs before any question: it refuses at once if the file
 * cannot be changed, reads it, and on OpenBSD unveils only what is needed
 * and pledges.  save_replace() tests the new text with "dhcpd -n", checks
 * that nobody changed the file meanwhile, keeps the old one as
 * FILE.YYYY-MM-DD-HHMMSS.bak and puts the new one in place with rename(2).
 * Each exits with a message, after changing nothing, if a step fails.
 * SIGHUP, SIGINT and SIGTERM wait while the file changes, and while
 * save_restart() restarts dhcpd and puts the old file back if it must;
 * the programs run meanwhile can still be stopped.
 */
#ifndef SAVE_H
#define SAVE_H

#include <sys/stat.h>

#include <limits.h>
#include <stddef.h>
#include <stdio.h>

/* Other paths are given only by the tests (make test-signal). */
#ifndef SAVE_CONF
#define SAVE_CONF	"/etc/dhcpd.conf"
#endif
#ifndef SAVE_DHCPD
#define SAVE_DHCPD	"/usr/sbin/dhcpd"
#endif
#ifndef SAVE_RCCTL
#define SAVE_RCCTL	"/usr/sbin/rcctl"
#endif

struct save {
	const char	*file;
	char		 dir[PATH_MAX];
	struct stat	 st;		/* mode and owner to keep */
	int		 is_default;	/* the file dhcpd reads */
	int		 have_dhcpd;	/* found before unveil hid it */
	char		*text;		/* the file as read */
	size_t		 len;
	char		 backup[PATH_MAX];	/* set by save_replace() */
};

/*
 * Open file for changing by the command cmd; also open leases (if not
 * NULL) for reading, returned in *lf.
 */
void	save_open(struct save *sv, const char *file, const char *cmd,
	    const char *leases, FILE **lf);
void	save_replace(struct save *sv, const char *text, size_t len,
	    int no_test);

/*
 * rcctl restart dhcpd.  Returns 0; if dhcpd does not start, puts the old
 * file back, restarts dhcpd with it and exits.
 */
int	save_restart(struct save *sv);

/*
 * After save_replace(): dhcpd reads its file only when it starts, so
 * offer to restart it, and print running if it runs with the new file.
 * Only said, not offered, for a file dhcpd does not read.
 */
void	save_offer_restart(struct save *sv, const char *running);

/* Run a program without a shell; its exit status, or -1. */
int	save_run(const char *path, char *const argv[]);

#endif
