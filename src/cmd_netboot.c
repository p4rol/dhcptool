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
 * dhcptool netboot: give a host of dhcpd.conf(5) a boot file and a boot
 * server, so that its client can netboot, or take them away.
 *
 * The host is chosen as for remove (choose.c).  Its own filename and
 * next-server statements go and, unless the answer is "off", one of each
 * is added at the end of its block (netboot.c).  Before saving, every host
 * must read back the same, with only this host's boot file and boot server
 * changed.  Saving, the dated backup and the restart are as for add
 * (save.c).
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "choose.h"
#include "conf.h"
#include "dhcptool.h"
#include "lease.h"
#include "local.h"
#include "netboot.h"
#include "save.h"

void
usage_netboot(FILE *f)
{
	fputs("dhcptool netboot [-Dy] [-f file] [-s address] "
	    "[host [file | off]]\n", f);
}

static const char help_text[] =
    "\n"
    "Give a host of an OpenBSD dhcpd.conf(5) file a boot file and a boot\n"
    "server, so that its client can netboot, or take them away with\n"
    "\"off\"; then offer to restart dhcpd.  The host is a name, MAC or\n"
    "address, or is chosen from a list.\n"
    "\n"
    "  -D          do not test the new file with dhcpd -n\n"
    "  -y          take the default answers, and save without asking\n"
    "  -f file     change file instead of " SAVE_CONF "\n"
    "  -s address  the boot server (next-server); by default, this\n"
    "              machine's address on the host's subnet\n"
    "  -h          show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_netboot(stdout);
	fputs(help_text, stdout);
}

/* One run of netboot: the options, the file and the answers. */
struct netboot_run {
	const char		*conf_file;
	const char		*given;		/* the host named, or NULL */
	const char		*file_arg;	/* the boot file or "off" */
	const char		*server_arg;	/* -s */
	int			 no_test;
	int			 no_ask;
	int			 asked;		/* a question was asked */
	struct save		 sv;
	struct conf_list	*c;
	uint32_t		 local[LOCAL_MAX];	/* this machine's */
	size_t			 nlocal;
	const struct conf_host	*h;
	int			 off;		/* take the boot file away */
	char			 file[NETBOOT_FILE_MAX + 1];
	char			 server[LEASE_IP_BUFSZ];
};

/* A boot file or -s from the command line, before the file is read. */
static void
check_args(const struct netboot_run *r)
{
	char why[NETBOOT_WHY_LEN], shown[4 * 40 + 1];
	uint32_t ip;

	if (r->file_arg != NULL && strcmp(r->file_arg, "off") != 0 &&
	    netboot_check_file(r->file_arg, why, sizeof(why)) == -1) {
		lease_vis(shown, sizeof(shown), r->file_arg,
		    strnlen(r->file_arg, 40), LEASE_VIS_SPACE);
		die_usage(usage_netboot, "boot file \"%s\": %s", shown, why);
	}
	if (r->server_arg != NULL && netboot_check_server(r->server_arg,
	    &ip, why, sizeof(why)) == -1) {
		lease_vis(shown, sizeof(shown), r->server_arg,
		    strnlen(r->server_arg, 40), LEASE_VIS_SPACE);
		die_usage(usage_netboot, "-s %s: %s", shown, why);
	}
}

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct netboot_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hs:y")) != -1) {
		switch (ch) {
		case 'D':
			r->no_test = 1;
			break;
		case 'f':
			r->conf_file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 's':
			r->server_arg = optarg;
			break;
		case 'y':
			r->no_ask = 1;
			break;
		case ':':
			die_usage(usage_netboot, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_netboot, "unknown option -%c", optopt);
			break;
		}
	}
	if (argc - optind > 2)
		die_usage(usage_netboot, "unexpected argument \"%s\"",
		    argv[optind + 2]);
	if (optind < argc)
		r->given = argv[optind];
	if (optind + 1 < argc)
		r->file_arg = argv[optind + 1];
	check_args(r);
	return 0;
}

/* The file, which must have hosts and no problems. */
static void
load(struct netboot_run *r)
{
	/* Before the sandbox: getifaddrs(3) needs the "route" promise. */
	r->nlocal = local_addresses(r->local, LOCAL_MAX);
	save_open(&r->sv, r->conf_file, "netboot", NULL, NULL);
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(r->sv.text, r->sv.len, r->c) == -1)
		die("%s: %s", r->conf_file, strerror(errno));
	if (r->c->problems_total > 0) {
		print_problems(r->conf_file, r->c->problems, r->c->nproblems,
		    r->c->problems_total);
		die("%s has problems: fix them before changing a host",
		    r->conf_file);
	}
	if (r->c->n == 0)
		die("%s has no hosts", r->conf_file);
}

/* "(line 12)", or "(line 12, outside the host block)". */
static void
from_text(int from, size_t line, char *buf, size_t size)
{
	snprintf(buf, size, "(line %zu%s)", line, from == CONF_BOOT_SCOPE ?
	    ", outside the host block" : "");
}

/* What the host has now. */
static void
show_now(const struct conf_host *h)
{
	char file[4 * CONF_FILE_MAX + 1], from[64];

	printf("\nHost %s (line %zu):\n", h->name, h->line);
	if (h->filename_from == CONF_BOOT_NONE)
		printf("  boot file    none\n");
	else {
		lease_vis(file, sizeof(file), h->filename, strlen(h->filename),
		    LEASE_VIS_SPACE);
		from_text(h->filename_from, h->filename_line, from,
		    sizeof(from));
		printf("  boot file    \"%s\" %s\n", file, from);
	}
	if (h->next_server_from == CONF_BOOT_NONE)
		printf("  boot server  none\n\n");
	else {
		from_text(h->next_server_from, h->next_server_line, from,
		    sizeof(from));
		printf("  boot server  %s %s\n\n", h->next_server, from);
	}
}

/* The answer to use first: the argument, or with -y the default. */
static const char *
first_answer(const char *arg, int no_ask, const char *def)
{
	if (arg != NULL)
		return arg;
	if (no_ask && def != NULL)
		return def;
	return NULL;
}

static void
ask_file(struct netboot_run *r)
{
	const struct conf_host *h = r->h;
	const char *def = NULL, *a;
	char why[NETBOOT_WHY_LEN];

	if (h->filename_from == CONF_BOOT_OWN && h->filename_bad == NULL &&
	    netboot_check_file(h->filename, why, sizeof(why)) == 0)
		def = h->filename;
	a = first_answer(r->file_arg, r->no_ask, def);
	if (a == NULL && r->no_ask)
		die_usage(usage_netboot, "give the boot file, or off");
	for (;;) {
		if (a == NULL) {
			r->asked = 1;
			if ((a = ask("Boot file (filename; off for none)",
			    def)) == NULL)
				stopped();
		}
		if (strcmp(a, "off") == 0) {
			r->off = 1;
			return;
		}
		if (netboot_check_file(a, why, sizeof(why)) == 0) {
			snprintf(r->file, sizeof(r->file), "%s", a);
			return;
		}
		choose_refused(why);
		a = NULL;
	}
}

static void
ask_server(struct netboot_run *r)
{
	const struct conf_host *h = r->h;
	char def[LEASE_IP_BUFSZ], why[NETBOOT_WHY_LEN];
	const char *a;
	uint32_t ip;

	def[0] = '\0';
	if (h->next_server_from == CONF_BOOT_OWN &&
	    netboot_check_server(h->next_server, &ip, why, sizeof(why)) == 0)
		snprintf(def, sizeof(def), "%s", h->next_server);
	else if (netboot_default_server(r->c, h, r->local, r->nlocal,
	    &ip) == 0)
		lease_format_ip(ip, def, sizeof(def));
	/* check_args() has checked it. */
	if (r->server_arg != NULL &&
	    netboot_check_server(r->server_arg, &ip, why, sizeof(why)) == 0) {
		lease_format_ip(ip, r->server, sizeof(r->server));
		return;
	}
	a = first_answer(NULL, r->no_ask, def[0] ? def : NULL);
	if (a == NULL && r->no_ask)
		die_usage(usage_netboot, "give the boot server with -s: this "
		    "machine has no address on the subnet of host %s",
		    h->name);
	for (;;) {
		if (a == NULL) {
			r->asked = 1;
			if ((a = ask("Boot server (next-server)",
			    def[0] ? def : NULL)) == NULL)
				stopped();
		}
		if (netboot_check_server(a, &ip, why, sizeof(why)) == 0) {
			lease_format_ip(ip, r->server, sizeof(r->server));
			return;
		}
		choose_refused(why);
		a = NULL;
	}
}

/* Nothing of its own to take away: say why, and stop. */
static void
nothing_to_take(const struct netboot_run *r)
{
	const struct conf_host *h = r->h;

	if (h->filename_from == CONF_BOOT_SCOPE)
		die("host %s gets its boot file from line %zu, outside its "
		    "host block: change that line instead", h->name,
		    h->filename_line);
	printf("Host %s does not netboot: nothing was changed.\n", h->name);
	exit(0);
}

/* The new text, read back and checked; its length in *len. */
static char *
new_text(const struct netboot_run *r, struct conf_list **ncp, size_t *len)
{
	const struct conf_host *h = r->h;
	const char *file = r->off ? NULL : r->file, *wrong;
	struct conf_list *nc;
	char *text;

	text = netboot_apply(r->sv.text, r->sv.len, h, file, r->server, len);
	if (text == NULL)
		die("cannot make the new text of host %s: nothing was changed",
		    h->name);
	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(text, *len, nc) == -1)
		die("%s", strerror(errno));
	wrong = netboot_verify(r->c, (size_t)(h - r->c->v), nc, file,
	    r->server);
	if (wrong != NULL)
		die("changing host %s would go wrong: %s; nothing was changed "
		    "(please report this)", h->name, wrong);
	*ncp = nc;
	return text;
}

static size_t
line_of(const char *buf, size_t off)
{
	size_t i, line = 1;

	for (i = 0; i < off; i++)
		line += buf[i] == '\n';
	return line;
}

/* The host block in the new text, numbered as it will be in the file. */
static void
show_new(const char *text, size_t len, const struct conf_host *h)
{
	const char *p = text + h->start_off, *end = text + h->end_off;
	size_t line;

	while (p > text && p[-1] != '\n')
		p--;
	while (end < text + len && *end != '\n')
		end++;
	line = line_of(text, (size_t)(p - text));
	printf("Host %s will be:\n\n", h->name);
	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		const char *stop = nl ? nl : end;

		printf("  %5zu  %.*s\n", line++, (int)(stop - p), p);
		p = nl ? nl + 1 : end;
	}
	putchar('\n');
}

/* Ask, save, say what changed and offer to restart dhcpd. */
static void
save(struct netboot_run *r, const char *text, size_t len,
    const struct conf_host *nh)
{
	char q[PATH_MAX + CONF_NAME_MAX + 32], file[4 * CONF_FILE_MAX + 1];

	if (!r->no_ask) {
		snprintf(q, sizeof(q), "Change host %s in %s? [y/N]",
		    r->h->name, r->conf_file);
		if (!ask_yes(q))
			stopped();
	}
	save_replace(&r->sv, text, len, r->no_test);
	lease_vis(file, sizeof(file), nh->filename, strlen(nh->filename),
	    LEASE_VIS_SPACE);
	if (!r->off)
		printf("\nHost %s now netboots: boot file \"%s\" from %s.\n",
		    nh->name, file, nh->next_server);
	else if (nh->filename_from == CONF_BOOT_SCOPE)
		printf("\nHost %s now gets boot file \"%s\" from line %zu, "
		    "outside its host block.\n", nh->name, file,
		    nh->filename_line);
	else
		printf("\nHost %s no longer netboots.\n", nh->name);
	printf("The previous version is %s.\n", r->sv.backup);
	printf("A client gets the change the next time it starts.\n");
	save_offer_restart(&r->sv, r->off ? "dhcpd is running without the "
	    "boot file." : "dhcpd is running with the new boot file.");
}

int
cmd_netboot(int argc, char *argv[])
{
	struct netboot_run r;
	struct conf_list *nc;
	const struct conf_host *nh;
	char *text;
	size_t len;

	memset(&r, 0, sizeof(r));
	r.conf_file = SAVE_CONF;
	if (options(&r, argc, argv) == 1)
		return 0;
	load(&r);
	r.h = choose_host(r.c, r.given);
	if (r.h->nboot_stmt > CONF_BOOT_STMTS)
		die("host %s has more than %d filename and next-server "
		    "statements: change it by hand", r.h->name,
		    CONF_BOOT_STMTS);
	show_now(r.h);
	ask_file(&r);
	if (r.off && r.h->nboot_stmt == 0)
		nothing_to_take(&r);
	if (!r.off)
		ask_server(&r);

	text = new_text(&r, &nc, &len);
	nh = &nc->v[r.h - r.c->v];
	if (len == r.sv.len && memcmp(text, r.sv.text, len) == 0) {
		printf("Host %s already has this boot file and boot server: "
		    "nothing was changed.\n", r.h->name);
		exit(0);
	}
	if (r.asked)
		putchar('\n');
	show_new(text, len, nh);
	save(&r, text, len, nh);

	free(text);
	conf_list_free(nc);
	free(nc);
	free(r.sv.text);
	conf_list_free(r.c);
	free(r.c);
	return 0;
}
