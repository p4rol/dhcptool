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
 * dhcptool hosts: list the host declarations in an OpenBSD dhcpd.conf(5).
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "conf.h"
#include "dhcptool.h"
#include "hosts.h"

#define DEFAULT_CONF	"/etc/dhcpd.conf"

void
usage_hosts(FILE *f)
{
	fputs("dhcptool hosts [-bci] [-f file]\n", f);
}

static const char help_text[] =
    "\n"
    "List the hosts in an OpenBSD dhcpd.conf(5) file.\n"
    "\n"
    "  -b       list only the hosts that netboot, with their boot file\n"
    "           and boot server\n"
    "  -c       write CSV instead of a table\n"
    "  -i       sort by IP address instead of host name\n"
    "  -f file  read file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_hosts(stdout);
	fputs(help_text, stdout);
}

/* -b: keep the hosts that netboot, in order; how many. */
static size_t
netboot_only(const struct conf_host **v, size_t n)
{
	size_t i, k = 0;

	for (i = 0; i < n; i++)
		if (v[i]->filename_from != CONF_BOOT_NONE)
			v[k++] = v[i];
	return k;
}

int
cmd_hosts(int argc, char *argv[])
{
	struct conf_list *c;
	const struct conf_host **v;
	const char *file = DEFAULT_CONF;
	FILE *f;
	size_t n;
	int ch, boot = 0, csv = 0, order = HOSTS_BY_NAME, rv;

	while ((ch = getopt(argc, argv, ":bcf:hi")) != -1) {
		switch (ch) {
		case 'b':
			boot = 1;
			break;
		case 'c':
			csv = 1;
			break;
		case 'f':
			file = optarg;
			break;
		case 'h':
			help();
			return 0;
		case 'i':
			order = HOSTS_BY_IP;
			break;
		case ':':
			die_usage(usage_hosts, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_hosts, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_hosts, "unexpected argument \"%s\"",
		    argv[optind]);

	f = open_file(file);
	drop_rpath();
	c = load_conf(f, file);

	if (hosts_sort(c, order, &v, &n) == -1)
		die("%s", strerror(errno));
	if (boot) {
		n = netboot_only(v, n);
		rv = csv ? hosts_boot_csv(stdout, v, n) :
		    hosts_boot_table(stdout, v, n);
	} else
		rv = csv ? hosts_csv(stdout, v, n) :
		    hosts_table(stdout, v, n);
	if (rv == -1)
		die("%s", strerror(errno));
	free(v);
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));

	print_problems(file, c->problems, c->nproblems, c->problems_total);
	ch = c->problems_total > 0;
	conf_list_free(c);
	free(c);
	return ch;
}
