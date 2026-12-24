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
 * dhcptool: show the hosts in dhcpd.conf and the leases in dhcpd.leases.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "compat.h"
#include "dhcptool.h"

#define READ_ONLY	"stdio rpath"
/* check -T unveils the TFTP directory, then narrows to READ_ONLY. */
#define CHECK_PROMISES	READ_ONLY " unveil"
/*
 * add, netboot, remove and tidy write the file and run dhcpd -n (and
 * rcctl); they unveil and then narrow these.  add and netboot also read
 * the interface addresses.
 */
#define WRITES		"stdio rpath wpath cpath fattr chown proc exec unveil"
#define ADD_PROMISES	WRITES " route"

static const struct command {
	const char	*name;
	int		(*run)(int, char *[]);
	usage_fn	*usage;
	const char	*promises;	/* pledge(2) before it runs */
} commands[] = {
	{ "add",	cmd_add,	usage_add,	ADD_PROMISES },
	{ "check",	cmd_check,	usage_check,	CHECK_PROMISES },
	{ "export",	cmd_export,	usage_export,	READ_ONLY },
	{ "hosts",	cmd_hosts,	usage_hosts,	READ_ONLY },
	{ "leases",	cmd_leases,	usage_leases,	READ_ONLY },
	{ "netboot",	cmd_netboot,	usage_netboot,	ADD_PROMISES },
	{ "remove",	cmd_remove,	usage_remove,	WRITES },
	{ "subnets",	cmd_subnets,	usage_subnets,	READ_ONLY },
	{ "tidy",	cmd_tidy,	usage_tidy,	WRITES },
};

#define NCOMMANDS	(sizeof(commands) / sizeof(commands[0]))

static void
usage(FILE *f)
{
	size_t i;

	for (i = 0; i < NCOMMANDS; i++) {
		fputs(i == 0 ? "usage: " : "       ", f);
		commands[i].usage(f);
	}
	fputs("       dhcptool -h | -V\n", f);
}

static const char help_text[] =
    "\n"
    "Add, list, remove and tidy the hosts of OpenBSD dhcpd(8), show its\n"
    "leases and subnets, and export its hosts for other tools.\n"
    "\n"
    "  add      add a host to /etc/dhcpd.conf, asking for its details\n"
    "  check    find mistakes in /etc/dhcpd.conf and conflicts with\n"
    "           the active leases\n"
    "  export   write the hosts in /etc/dhcpd.conf as hosts(5) lines,\n"
    "           or the hosts that netboot\n"
    "  hosts    list the hosts in /etc/dhcpd.conf\n"
    "  leases   list the leases in /var/db/dhcpd.leases\n"
    "  netboot  give a host in /etc/dhcpd.conf a boot file, or take\n"
    "           it away\n"
    "  remove   remove a host from /etc/dhcpd.conf\n"
    "  subnets  show how big each subnet is and how much of its\n"
    "           range is in use\n"
    "  tidy     indent /etc/dhcpd.conf evenly\n"
    "\n"
    "Run \"dhcptool COMMAND -h\" for the options of a command.\n";

static void
help(void)
{
	usage(stdout);
	fputs(help_text, stdout);
}

static void vwarn_prefixed(const char *, va_list) PRINTF_LIKE(1, 0);

static void
vwarn_prefixed(const char *fmt, va_list ap)
{
	fputs("dhcptool: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
}

void
die(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vwarn_prefixed(fmt, ap);
	va_end(ap);
	exit(1);
}

void
die_usage(usage_fn *u, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vwarn_prefixed(fmt, ap);
	va_end(ap);
	if (u == usage)
		usage(stderr);
	else {
		fputs("usage: ", stderr);
		u(stderr);
	}
	exit(1);
}

FILE *
open_file(const char *name)
{
	FILE *f;

	if ((f = fopen(name, "r")) == NULL)
		die("%s: %s", name, strerror(errno));
	return f;
}

void
drop_rpath(void)
{
#ifdef __OpenBSD__
	if (pledge("stdio", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
}

char *
read_all(FILE *f, const char *name, size_t *len)
{
	char *buf = NULL, *nbuf;
	size_t cap = 0, n = 0, r;

	for (;;) {
		size_t want;

		if (n == cap) {
			/* One byte over the limit tells full from too long. */
			size_t ncap = cap ? cap * 2 : 65536;

			if (cap > MAX_FILE_SIZE)
				die("%s: larger than 256 MB", name);
			if (ncap > MAX_FILE_SIZE + 1)
				ncap = MAX_FILE_SIZE + 1;
			if ((nbuf = realloc(buf, ncap)) == NULL)
				die("%s: %s", name, strerror(errno));
			buf = nbuf;
			cap = ncap;
		}
		want = cap - n;
		r = fread(buf + n, 1, want, f);
		n += r;
		if (r < want) {
			if (ferror(f))
				die("%s: %s", name, strerror(errno));
			break;
		}
	}
	*len = n;
	return buf;
}

struct conf_list *
load_conf(FILE *f, const char *name)
{
	struct conf_list *c;
	char *buf;
	size_t len;

	buf = read_all(f, name, &len);
	fclose(f);
	if ((c = calloc(1, sizeof(*c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(buf, len, c) == -1)
		die("%s: %s", name, strerror(errno));
	free(buf);
	return c;
}

struct lease_list *
load_leases(FILE *f, const char *name)
{
	struct lease_list *l;
	char *buf;
	size_t len;

	buf = read_all(f, name, &len);
	fclose(f);
	/* struct lease_list holds its problems: keep it off the stack. */
	if ((l = calloc(1, sizeof(*l))) == NULL)
		die("%s", strerror(errno));
	if (lease_parse(buf, len, l) == -1)
		die("%s: %s", name, strerror(errno));
	free(buf);
	return l;
}

#define ANSWER_MAX	1024

char *
ask(const char *question, const char *def)
{
	static char *line;
	static size_t cap;
	ssize_t n;
	char *p;

	if (def != NULL && def[0] != '\0')
		printf("%s [%s]: ", question, def);
	else
		printf("%s: ", question);
	fflush(stdout);
	if ((n = getline(&line, &cap, stdin)) == -1) {
		putchar('\n');
		return NULL;
	}
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r' ||
	    line[n - 1] == ' ' || line[n - 1] == '\t'))
		line[--n] = '\0';
	/* Answers from a file or pipe: show them, as a terminal would. */
	if (!isatty(STDIN_FILENO)) {
		char shown[64];

		lease_vis(shown, sizeof(shown), line, (size_t)n,
		    LEASE_VIS_SPACE);
		printf("%s\n", shown);
	}
	for (p = line; *p == ' ' || *p == '\t'; p++)
		;
	if (*p == '\0' && def != NULL)
		return (char *)(uintptr_t)def;
	if (strlen(p) > ANSWER_MAX)
		p[ANSWER_MAX] = '\0';
	return p;
}

int
ask_yes(const char *question)
{
	char *a = ask(question, NULL);

	return a != NULL && (strcmp(a, "y") == 0 || strcmp(a, "Y") == 0 ||
	    strcmp(a, "yes") == 0 || strcmp(a, "Yes") == 0);
}

void
stopped(void)
{
	printf("Stopped: nothing was changed.\n");
	exit(1);
}

int
number_arg(usage_fn *u, int opt, const char *arg, int min, int max)
{
	const char *why;
	long long v;

	v = strtonum(arg, min, max, &why);
	if (why != NULL)
		die_usage(u, "-%c wants a whole number from %d to %d, not "
		    "\"%s\"", opt, min, max, arg);
	return (int)v;
}

size_t
answer_number(const char *a, size_t n)
{
	const char *why;
	long long v;

	v = strtonum(a, 1, n > LLONG_MAX ? LLONG_MAX : (long long)n, &why);
	return why == NULL ? (size_t)v : 0;
}

void
print_problems(const char *name, const struct lease_problem *p, size_t n,
    size_t total)
{
	size_t i;

	for (i = 0; i < n; i++)
		fprintf(stderr, "dhcptool: %s:%zu: %s\n", name, p[i].line,
		    p[i].msg);
	if (total > n)
		fprintf(stderr, "dhcptool: %s: %zu more problems not shown\n",
		    name, total - n);
}

int
main(int argc, char *argv[])
{
	size_t i;

	/* Each command starts with its own promises; add narrows its own. */
	for (i = 0; argc >= 2 && i < NCOMMANDS; i++)
		if (strcmp(argv[1], commands[i].name) == 0) {
#ifdef __OpenBSD__
			if (pledge(commands[i].promises, NULL) == -1)
				die("pledge: %s", strerror(errno));
#endif
			return commands[i].run(argc - 1, argv + 1);
		}
#ifdef __OpenBSD__
	if (pledge("stdio", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
	if (argc < 2)
		die_usage(usage, "no command given");
	if (strcmp(argv[1], "-h") == 0 && argc == 2) {
		help();
		return 0;
	}
	if (strcmp(argv[1], "-V") == 0 && argc == 2) {
		puts("dhcptool " DHCPTOOL_VERSION);
		return 0;
	}
	if (argv[1][0] == '-')
		die_usage(usage, "unknown option \"%s\": give the command "
		    "first", argv[1]);
	die_usage(usage, "unknown command \"%s\"", argv[1]);
}
