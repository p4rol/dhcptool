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
 * dhcptool subnets: how big each subnet in dhcpd.conf(5) is, and how much
 * of its dynamic range is in use.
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

#include "conf.h"
#include "dhcptool.h"
#include "lease.h"
#include "subnets.h"

#define DEFAULT_CONF	"/etc/dhcpd.conf"
#define DEFAULT_LEASES	"/var/db/dhcpd.leases"

void
usage_subnets(FILE *f)
{
	fputs("dhcptool subnets [-cL] [-f file] [-l file]\n", f);
}

static const char help_text[] =
    "\n"
    "Show how big each subnet in an OpenBSD dhcpd.conf(5) file is, and\n"
    "how much of its dynamic range is leased.\n"
    "\n"
    "  -c       write CSV instead of a table\n"
    "  -L       do not read a lease file\n"
    "  -f file  read file instead of " DEFAULT_CONF "\n"
    "  -l file  read leases from file instead of " DEFAULT_LEASES "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_subnets(stdout);
	fputs(help_text, stdout);
}

int
cmd_subnets(int argc, char *argv[])
{
	struct conf_list *c;
	struct lease_list *l = NULL;
	struct subnet_stat *st;
	const char *conf_file = DEFAULT_CONF, *leases_file = DEFAULT_LEASES;
	FILE *cf, *lf = NULL;
	size_t n, problems;
	int ch, csv = 0, no_leases = 0;

	while ((ch = getopt(argc, argv, ":Lcf:hl:")) != -1) {
		switch (ch) {
		case 'L':
			no_leases = 1;
			break;
		case 'c':
			csv = 1;
			break;
		case 'f':
			conf_file = optarg;
			break;
		case 'h':
			help();
			return 0;
		case 'l':
			leases_file = optarg;
			break;
		case ':':
			die_usage(usage_subnets, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_subnets, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_subnets, "unexpected argument \"%s\"",
		    argv[optind]);

	cf = open_file(conf_file);
	if (!no_leases)
		lf = open_file(leases_file);
	drop_rpath();

	c = load_conf(cf, conf_file);
	problems = c->problems_total;
	if (lf != NULL) {
		l = load_leases(lf, leases_file);
		problems += l->problems_total;
	}

	if (subnets_stats(c, l, (int64_t)time(NULL), &st, &n) == -1)
		die("%s", strerror(errno));
	if (csv)
		subnets_csv(stdout, st, n, l != NULL);
	else if (subnets_table(stdout, st, n, l != NULL) == -1)
		die("%s", strerror(errno));
	free(st);
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));

	print_problems(conf_file, c->problems, c->nproblems,
	    c->problems_total);
	conf_list_free(c);
	free(c);
	if (l != NULL) {
		print_problems(leases_file, l->problems, l->nproblems,
		    l->problems_total);
		lease_list_free(l);
		free(l);
	}
	return problems > 0;
}
