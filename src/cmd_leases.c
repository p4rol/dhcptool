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
 * dhcptool leases: list the leases in an OpenBSD dhcpd(8) lease file.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dhcptool.h"
#include "lease.h"
#include "report.h"

#define DEFAULT_LEASES	"/var/db/dhcpd.leases"

void
usage_leases(FILE *f)
{
	fputs("dhcptool leases [-AEFHcs] [-f file]\n", f);
}

static const char help_text[] =
    "\n"
    "List the leases in an OpenBSD dhcpd(8) lease file.\n"
    "\n"
    "  -A       show leases in every state\n"
    "  -E       show expired and abandoned leases only\n"
    "  -F       show active leases only (the default, except with -s)\n"
    "  -H       show every record for an address, not only the latest\n"
    "  -c       write CSV instead of a table\n"
    "  -s       count records and leased time per address (every\n"
    "           record, every state unless -E or -F is given)\n"
    "  -f file  read file instead of " DEFAULT_LEASES "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_leases(stdout);
	fputs(help_text, stdout);
}

/* The options of leases. */
struct leases_opts {
	const char	*file;
	int		 states;	/* REPORT_ACTIVE, ... */
	int		 history;
	int		 csv;
	int		 stats;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct leases_opts *o, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":AEFHcf:hs")) != -1) {
		int st = 0;

		switch (ch) {
		case 'A':
			st = REPORT_ALL;
			break;
		case 'E':
			st = REPORT_EXPIRED;
			break;
		case 'F':
			st = REPORT_ACTIVE;
			break;
		case 'H':
			o->history = 1;
			break;
		case 'c':
			o->csv = 1;
			break;
		case 'f':
			o->file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 's':
			o->stats = 1;
			break;
		case ':':
			die_usage(usage_leases, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_leases, "unknown option -%c", optopt);
			break;
		}
		if (st != 0) {
			if (o->states != 0 && o->states != st)
				die_usage(usage_leases,
				    "-A, -E and -F cannot be combined");
			o->states = st;
		}
	}
	if (optind < argc)
		die_usage(usage_leases, "unexpected argument \"%s\"",
		    argv[optind]);
	if (o->states == 0)
		o->states = o->stats ? REPORT_ALL : REPORT_ACTIVE;
	return 0;
}

/* The leases, or with -s the statistics, as a table or CSV. */
static void
show(const struct leases_opts *o, const struct lease_list *l, int64_t now)
{
	if (o->stats) {
		struct ip_stat *s;
		size_t ns;

		if (report_stats(l, now, o->states, &s, &ns) == -1)
			die("%s", strerror(errno));
		if (o->csv)
			report_stats_csv(stdout, s, ns);
		else
			report_stats_table(stdout, s, ns);
		free(s);
	} else {
		const struct lease **v;
		size_t n;

		if (report_select(l, now, o->states, o->history, &v,
		    &n) == -1)
			die("%s", strerror(errno));
		if (o->csv)
			report_csv(stdout, v, n, now);
		else
			report_table(stdout, v, n, now);
		free(v);
	}
}

int
cmd_leases(int argc, char *argv[])
{
	struct leases_opts o = { DEFAULT_LEASES, 0, 0, 0, 0 };
	struct lease_list *l;
	FILE *f;
	int rv;

	if (options(&o, argc, argv) == 1)
		return 0;
	f = open_file(o.file);
	drop_rpath();
	l = load_leases(f, o.file);
	show(&o, l, (int64_t)time(NULL));
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));

	print_problems(o.file, l->problems, l->nproblems, l->problems_total);
	rv = l->problems_total > 0;
	lease_list_free(l);
	free(l);
	return rv;
}
