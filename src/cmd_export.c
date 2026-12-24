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
 * dhcptool export: the hosts of an OpenBSD dhcpd.conf(5) as hosts(5)
 * lines, for another tool to read, such as "unboundtool import".
 *
 * Nothing is written unless the whole file reads cleanly: a reader of the
 * output cannot tell a short list from a host that went away.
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
#include "export.h"

#define DEFAULT_CONF	"/etc/dhcpd.conf"

void
usage_export(FILE *f)
{
	fputs("dhcptool export [-f file] hosts | netboot\n", f);
}

static const char help_text[] =
    "\n"
    "hosts: write the hosts of an OpenBSD dhcpd.conf(5) file as hosts(5)\n"
    "lines, \"ADDRESS<tab>NAME\", one for each fixed IPv4 address, under\n"
    "the name dhcpd gives the host in option host-name.\n"
    "\n"
    "netboot: write the hosts that netboot, one line each:\n"
    "\"NAME<tab>MAC<tab>ADDRESS<tab>FILE<tab>SERVER\", with \"-\" for an\n"
    "address or boot server that a host does not have.\n"
    "\n"
    "Hosts left out are listed on standard error.  If the file has\n"
    "problems, nothing is written.\n"
    "\n"
    "  -f file  read file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_export(stdout);
	fputs(help_text, stdout);
}

int
cmd_export(int argc, char *argv[])
{
	struct conf_list *c;
	struct export_notes notes;
	const char *file = DEFAULT_CONF;
	FILE *f;
	size_t i;
	int ch, netboot;

	while ((ch = getopt(argc, argv, ":f:h")) != -1) {
		switch (ch) {
		case 'f':
			file = optarg;
			break;
		case 'h':
			help();
			return 0;
		case ':':
			die_usage(usage_export, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_export, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind == argc)
		die_usage(usage_export, "say what to export: hosts or netboot");
	netboot = strcmp(argv[optind], "netboot") == 0;
	if (!netboot && strcmp(argv[optind], "hosts") != 0)
		die_usage(usage_export, "cannot export \"%s\": only hosts or "
		    "netboot", argv[optind]);
	if (optind + 1 < argc)
		die_usage(usage_export, "unexpected argument \"%s\"",
		    argv[optind + 1]);

	f = open_file(file);
	drop_rpath();
	c = load_conf(f, file);
	if (c->problems_total > 0) {
		print_problems(file, c->problems, c->nproblems,
		    c->problems_total);
		die("%s has problems: nothing was exported", file);
	}

	memset(&notes, 0, sizeof(notes));
	if ((netboot ? export_netboot(stdout, c, &notes) :
	    export_hosts(stdout, c, &notes)) == -1) {
		if (ferror(stdout))
			die("standard output: %s", strerror(errno));
		die("%s", strerror(errno));
	}
	for (i = 0; i < notes.n; i++)
		fprintf(stderr, "dhcptool: %s:%zu: %s\n", file,
		    notes.v[i].line, notes.v[i].msg);
	export_notes_free(&notes);
	conf_list_free(c);
	free(c);
	return 0;
}
