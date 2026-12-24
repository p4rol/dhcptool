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
 * dhcptool remove: take a host out of dhcpd.conf(5).
 *
 * The host is chosen from a list, by number, name, MAC or address.  Its
 * block, the comment lines just above it, and a blank line that would be
 * doubled go (remove.c); before saving, every other host must read back
 * unchanged and in order.  Saving, the dated backup and the restart are
 * as for add (save.c).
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
#include <time.h>
#include <unistd.h>

#include "choose.h"
#include "conf.h"
#include "dhcptool.h"
#include "lease.h"
#include "remove.h"
#include "report.h"
#include "save.h"

#define DEFAULT_LEASES	"/var/db/dhcpd.leases"

void
usage_remove(FILE *f)
{
	fputs("dhcptool remove [-Dy] [-f file] [-l file] [name | mac | address]"
	    "\n", f);
}

static const char help_text[] =
    "\n"
    "Remove a host from an OpenBSD dhcpd.conf(5) file, chosen by name,\n"
    "MAC or address, or from a list; then offer to restart dhcpd.\n"
    "\n"
    "  -D       do not test the new file with dhcpd -n\n"
    "  -y       remove it without asking first\n"
    "  -f file  change file instead of " SAVE_CONF "\n"
    "  -l file  read leases from file instead of " DEFAULT_LEASES "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_remove(stdout);
	fputs(help_text, stdout);
}

/* The lines that go, numbered as in the file. */
static void
show_span(const char *buf, const struct remove_span *sp)
{
	const char *p = buf + sp->off, *end = buf + sp->off + sp->len;
	size_t line = sp->first_line;

	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		const char *stop = nl ? nl : end;

		printf("  %5zu  %.*s\n", line++, (int)(stop - p), p);
		p = nl ? nl + 1 : end;
	}
}

/* Every host but the removed one, unchanged and in order. */
static int
rest_unchanged(const struct conf_list *c, const struct conf_host *gone,
    const struct conf_list *nc)
{
	size_t i, k = 0;

	if (nc->n + 1 != c->n || nc->nsubnet != c->nsubnet ||
	    nc->problems_total != 0)
		return 0;
	for (i = 0; i < c->n; i++) {
		if (&c->v[i] == gone)
			continue;
		if (!conf_host_equal(&c->v[i], &nc->v[k++]))
			return 0;
	}
	return 1;
}

/* One run of remove: the options and the files. */
struct remove_run {
	const char		*conf_file;
	const char		*leases_file;
	const char		*given;		/* the host named, or NULL */
	int			 no_test;
	int			 no_ask;
	struct save		 sv;
	struct conf_list	*c;
	struct lease_list	*l;
	int64_t			 now;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct remove_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hl:y")) != -1) {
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
		case 'l':
			r->leases_file = optarg;
			break;
		case 'y':
			r->no_ask = 1;
			break;
		case ':':
			die_usage(usage_remove, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_remove, "unknown option -%c", optopt);
			break;
		}
	}
	if (argc - optind > 1)
		die_usage(usage_remove, "unexpected argument \"%s\"",
		    argv[optind + 1]);
	if (optind < argc)
		r->given = argv[optind];
	return 0;
}

/* The file, which must have hosts and no problems, and the leases. */
static void
load(struct remove_run *r)
{
	FILE *lf = NULL;

	save_open(&r->sv, r->conf_file, "remove", r->leases_file, &lf);
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(r->sv.text, r->sv.len, r->c) == -1)
		die("%s: %s", r->conf_file, strerror(errno));
	if (r->c->problems_total > 0) {
		print_problems(r->conf_file, r->c->problems, r->c->nproblems,
		    r->c->problems_total);
		die("%s has problems: fix them before removing a host",
		    r->conf_file);
	}
	if (r->c->n == 0)
		die("%s has no hosts", r->conf_file);
	r->l = load_leases(lf, r->leases_file);
	r->now = (int64_t)time(NULL);
}

/*
 * The text without host h and the comments above it, which *sp gives,
 * with its length in *len.  The other hosts must read back the same.
 */
static char *
new_text(const struct remove_run *r, const struct conf_host *h,
    struct remove_span *sp, size_t *len)
{
	struct conf_list *nc;
	char *text;

	remove_span(r->sv.text, r->sv.len, h, sp);
	if ((text = remove_apply(r->sv.text, r->sv.len, sp, len)) == NULL)
		die("%s", strerror(errno));
	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(text, *len, nc) == -1)
		die("%s", strerror(errno));
	if (!rest_unchanged(r->c, h, nc))
		die("removing host %s would change more than its block; "
		    "nothing was changed (please report this)", h->name);
	conf_list_free(nc);
	free(nc);
	return text;
}

/*
 * dhcpd keeps no record of fixed-address leases: the active dynamic
 * lease of the client of host h, if it has one.
 */
static const struct lease *
dynamic_lease(const struct remove_run *r, const struct conf_host *h)
{
	const struct lease *le = NULL, **v;
	size_t i, n;

	if (h->hw_len != 6)
		return NULL;
	if (report_select(r->l, r->now, REPORT_ACTIVE, 0, &v, &n) == -1)
		die("%s", strerror(errno));
	for (i = 0; i < n; i++)
		if (v[i]->hw_len == 6 && memcmp(v[i]->hw, h->hw, 6) == 0)
			le = v[i];
	free(v);
	return le;
}

/* The lines that go, and the client's dynamic lease. */
static void
show_host(const struct remove_run *r, const struct conf_host *h,
    const struct remove_span *sp)
{
	const struct lease *le;

	if (sp->first_line == sp->last_line)
		printf("\nHost %s is line %zu of %s", h->name, sp->first_line,
		    r->conf_file);
	else
		printf("\nHost %s is lines %zu-%zu of %s", h->name,
		    sp->first_line, sp->last_line, r->conf_file);
	if (sp->comment_lines > 0)
		printf(",\nwith the comment%s above it",
		    sp->comment_lines == 1 ? "" : "s");
	printf(":\n\n");
	show_span(r->sv.text, sp);
	putchar('\n');
	if ((le = dynamic_lease(r, h)) != NULL) {
		char ip[LEASE_IP_BUFSZ], t[LEASE_TIME_BUFSZ];

		lease_format_ip(le->ip, ip, sizeof(ip));
		lease_format_time(le->ends, LEASE_TIME_TABLE, t, sizeof(t));
		printf("It also has a dynamic lease on %s until %s UTC.\n\n",
		    ip, t);
	}
}

/* Without -y ask first; save, say what changed, offer to restart dhcpd. */
static void
remove_host(struct remove_run *r, const struct conf_host *h,
    const char *text, size_t len)
{
	char ip[LEASE_IP_BUFSZ], running[CONF_NAME_MAX + 64];

	if (!r->no_ask) {
		char q[PATH_MAX + 64];

		snprintf(q, sizeof(q), "Remove it from %s? [y/N]",
		    r->conf_file);
		if (!ask_yes(q))
			stopped();
	}
	save_replace(&r->sv, text, len, r->no_test);
	printf("\nRemoved host %s from %s.\n", h->name, r->conf_file);
	printf("The previous version is %s.\n", r->sv.backup);
	if (h->naddr > 0) {
		if (h->addr[0].name[0] != '\0')
			snprintf(ip, sizeof(ip), "%.*s", (int)sizeof(ip) - 1,
			    h->addr[0].name);
		else
			lease_format_ip(h->addr[0].ip, ip, sizeof(ip));
		printf("\nA client using %s keeps it until its lease runs out "
		    "or it\nreconnects; then dhcpd gives it an address from "
		    "the dynamic range.\n", ip);
	}
	snprintf(running, sizeof(running),
	    "dhcpd is running without host %s.", h->name);
	save_offer_restart(&r->sv, running);
}

int
cmd_remove(int argc, char *argv[])
{
	struct remove_run r;
	struct remove_span sp;
	const struct conf_host *h;
	char *text;
	size_t len;

	memset(&r, 0, sizeof(r));
	r.conf_file = SAVE_CONF;
	r.leases_file = DEFAULT_LEASES;
	if (options(&r, argc, argv) == 1)
		return 0;
	load(&r);
	h = choose_host(r.c, r.given);
	text = new_text(&r, h, &sp, &len);
	show_host(&r, h, &sp);
	remove_host(&r, h, text, len);

	free(text);
	free(r.sv.text);
	conf_list_free(r.c);
	free(r.c);
	lease_list_free(r.l);
	free(r.l);
	return 0;
}
