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
 * dhcptool check: find mistakes in dhcpd.conf(5), and conflicts between it
 * and the leases in dhcpd.leases(5).
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/stat.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "check.h"
#include "conf.h"
#include "dhcptool.h"
#include "lease.h"
#include "report.h"

#define DEFAULT_CONF	"/etc/dhcpd.conf"
#define DEFAULT_LEASES	"/var/db/dhcpd.leases"
#define STR(x)		#x
#define XSTR(x)		STR(x)

void
usage_check(FILE *f)
{
	fputs("dhcptool check [-L] [-f file] [-l file] [-T dir] [-t percent]"
	    "\n", f);
}

static const char help_text[] =
    "\n"
    "Find mistakes in an OpenBSD dhcpd.conf(5) file, and conflicts\n"
    "between it and the active leases.\n"
    "\n"
    "  -L          do not read a lease file\n"
    "  -f file     read file instead of " DEFAULT_CONF "\n"
    "  -l file     read leases from file instead of\n"
    "              " DEFAULT_LEASES "\n"
    "  -T dir      check that the boot file of each host that netboots\n"
    "              is in dir, the directory that tftpd serves\n"
    "  -t percent  report ranges at least this full (default "
    XSTR(CHECK_FULL_DEFAULT) ")\n"
    "  -h          show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_check(stdout);
	fputs(help_text, stdout);
}

static const char *
plural(size_t n, const char *one, const char *many)
{
	return n == 1 ? one : many;
}

/* The options of check. */
struct check_opts {
	const char	*conf_file;
	const char	*leases_file;
	const char	*tftp_root;	/* -T, or NULL */
	int		 no_leases;
	int		 full;		/* -t: percent */
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct check_opts *o, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":LT:f:hl:t:")) != -1) {
		switch (ch) {
		case 'L':
			o->no_leases = 1;
			break;
		case 'T':
			o->tftp_root = optarg;
			break;
		case 'f':
			o->conf_file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'l':
			o->leases_file = optarg;
			break;
		case 't':
			o->full = number_arg(usage_check, 't', optarg, 1, 100);
			break;
		case ':':
			die_usage(usage_check, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_check, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_check, "unexpected argument \"%s\"",
		    argv[optind]);
	return 0;
}

/*
 * After the files are open: with -T, only the TFTP directory can still be
 * read; else nothing more can be.
 */
static void
sandbox(const char *tftp_root)
{
	struct stat st;

	if (tftp_root == NULL) {
		drop_rpath();
		return;
	}
	if (stat(tftp_root, &st) == -1)
		die("%s: %s", tftp_root, strerror(errno));
	if (!S_ISDIR(st.st_mode))
		die("%s: not a directory", tftp_root);
#ifdef __OpenBSD__
	if (unveil(tftp_root, "r") == -1 || unveil(NULL, NULL) == -1)
		die("unveil: %s", strerror(errno));
	if (pledge("stdio rpath", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
}

/* How many leases are active at now. */
static size_t
count_active(const struct lease_list *l, int64_t now)
{
	const struct lease **active;
	size_t n;

	if (report_select(l, now, REPORT_ACTIVE, 0, &active, &n) == -1)
		die("%s", strerror(errno));
	free(active);
	return n;
}

/*
 * "32 hosts, 1 subnet, 5 active leases: no problems found", with the
 * problems reading the files, if any, and the leases only if read.
 */
static void
summary(const struct conf_list *c, const struct lease_list *l,
    size_t nactive, size_t problems, size_t found)
{
	printf("%zu %s, %zu %s", c->n, plural(c->n, "host", "hosts"),
	    c->nsubnet, plural(c->nsubnet, "subnet", "subnets"));
	if (l != NULL)
		printf(", %zu active %s", nactive,
		    plural(nactive, "lease", "leases"));
	if (problems > 0)
		printf(": %zu %s reading the files, and", problems,
		    plural(problems, "problem", "problems"));
	else
		fputc(':', stdout);
	if (found == 0)
		printf(" no problems found");
	else
		printf(" %zu %s found", found,
		    plural(found, "problem", "problems"));
	printf("%s\n", problems > 0 ? " in what was read" : "");
}

int
cmd_check(int argc, char *argv[])
{
	struct check_opts o = {
		DEFAULT_CONF, DEFAULT_LEASES, NULL, 0, CHECK_FULL_DEFAULT
	};
	struct conf_list *c;
	struct lease_list *l = NULL;
	struct findings found;
	FILE *cf, *lf = NULL;
	size_t i, nactive = 0, problems;
	int64_t now;
	int rv;

	if (options(&o, argc, argv) == 1)
		return 0;
	cf = open_file(o.conf_file);
	if (!o.no_leases)
		lf = open_file(o.leases_file);
	sandbox(o.tftp_root);

	c = load_conf(cf, o.conf_file);
	problems = c->problems_total;
	now = (int64_t)time(NULL);
	if (lf != NULL) {
		l = load_leases(lf, o.leases_file);
		problems += l->problems_total;
		nactive = count_active(l, now);
	}

	/* What could not be read comes first: the checks miss it. */
	print_problems(o.conf_file, c->problems, c->nproblems,
	    c->problems_total);
	if (l != NULL)
		print_problems(o.leases_file, l->problems, l->nproblems,
		    l->problems_total);

	memset(&found, 0, sizeof(found));
	if (check_run(c, l, o.leases_file, now, o.full, &found) == -1 ||
	    (o.tftp_root != NULL &&
	    check_tftp(c, o.tftp_root, &found) == -1))
		die("%s", strerror(errno));
	for (i = 0; i < found.n; i++)
		printf("%s:%zu: %s\n", o.conf_file, found.v[i].line,
		    found.v[i].msg);
	summary(c, l, nactive, problems, found.n);
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));

	rv = found.n > 0 || problems > 0;
	check_free(&found);
	conf_list_free(c);
	free(c);
	if (l != NULL) {
		lease_list_free(l);
		free(l);
	}
	return rv;
}
