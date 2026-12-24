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
 * dhcptool add: add a host to dhcpd.conf(5), asking for what it needs.
 *
 * Every answer is checked against the file and the leases; one that is
 * refused is asked for again with the reason.  The new file must parse,
 * add no check problems and pass "dhcpd -n" before it replaces the old
 * one, which is kept with the date in its name (save.c).  dhcpd reads its
 * file only when it starts, so the last step offers to restart it.
 */
#ifndef __OpenBSD__
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "add.h"
#include "check.h"
#include "conf.h"
#include "dhcptool.h"
#include "lease.h"
#include "local.h"
#include "report.h"
#include "save.h"

#define DEFAULT_LEASES	"/var/db/dhcpd.leases"

void
usage_add(FILE *f)
{
	fputs("dhcptool add [-DLy] [-f file] [-i address] [-l file] [-m mac] "
	    "[-n name]\n", f);
}

static const char help_text[] =
    "\n"
    "Add a host to an OpenBSD dhcpd.conf(5) file, asking for what is\n"
    "not given, then offer to restart dhcpd.\n"
    "\n"
    "  -D          do not test the new file with dhcpd -n\n"
    "  -L          choose the host from the active leases\n"
    "  -y          take the default answers, and add it without\n"
    "              asking first\n"
    "  -f file     change file instead of " SAVE_CONF "\n"
    "  -i address  its fixed address\n"
    "  -l file     read leases from file instead of\n"
    "              " DEFAULT_LEASES "\n"
    "  -m mac      its MAC address\n"
    "  -n name     its host name\n"
    "  -h          show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_add(stdout);
	fputs(help_text, stdout);
}

/*
 * The answer to try before asking: a value given with an option, or with
 * -y the default.  NULL means ask.
 */
static char *
first_answer(const char *given, int take_default, const char *def)
{
	if (given != NULL)
		return (char *)(uintptr_t)given;
	if (take_default && def != NULL && def[0] != '\0')
		return (char *)(uintptr_t)def;
	return NULL;
}

static void
refused(const char *why)
{
	printf("  Not accepted: %s.\n", why);
}

static int
reserved(const struct conf_list *c, const uint8_t hw[6])
{
	size_t i;

	for (i = 0; i < c->n; i++)
		if (c->v[i].hw_len == 6 &&
		    strcmp(c->v[i].hw_type, "ethernet") == 0 &&
		    memcmp(c->v[i].hw, hw, 6) == 0)
			return 1;
	return 0;
}

/* "subnet 192.168.10.0/24", or with its netmask if that is no prefix. */
static void
label_of(const struct conf_subnet *s, char *buf, size_t size)
{
	char net[LEASE_IP_BUFSZ], mask[LEASE_IP_BUFSZ];
	uint32_t inv = ~s->mask;
	int bits = 0;

	lease_format_ip(s->net & s->mask, net, sizeof(net));
	lease_format_ip(s->mask, mask, sizeof(mask));
	if ((inv & (inv + 1)) == 0) {
		for (; inv != 0; inv >>= 1)
			bits++;
		snprintf(buf, size, "subnet %s/%d", net, 32 - bits);
	} else
		snprintf(buf, size, "subnet %s netmask %s", net, mask);
}

static size_t
subnet_index(const struct conf_list *c, uint32_t ip)
{
	size_t i;

	for (i = 0; i < c->nsubnet; i++)
		if ((ip & c->subnet[i].mask) ==
		    (c->subnet[i].net & c->subnet[i].mask))
			return i;
	return c->nsubnet;
}

/* -L: list the active leases of clients without a host; pick one. */
static const struct lease *
pick_lease(const struct add_ctx *x)
{
	const struct lease **v, **mine, *le;
	char mac[3 * LEASE_HW_MAX + 1], t[LEASE_TIME_BUFSZ], q[64];
	char name[4 * LEASE_NAME_MAX + 1], ip[LEASE_IP_BUFSZ], *a;
	size_t i, n, k = 0;
	size_t choice;

	if (report_select(x->l, x->now, REPORT_ACTIVE, 0, &v, &n) == -1)
		die("%s", strerror(errno));
	if ((mine = calloc(n ? n : 1, sizeof(*mine))) == NULL)
		die("%s", strerror(errno));
	for (i = 0; i < n; i++)
		if (v[i]->hw_len == 6 &&
		    strcmp(v[i]->hw_type, "ethernet") == 0 &&
		    !reserved(x->c, v[i]->hw))
			mine[k++] = v[i];
	free(v);
	if (k == 0) {
		free(mine);
		printf("No active lease belongs to a client without a host.\n");
		stopped();
	}
	printf("Active leases of clients without a host:\n\n");
	for (i = 0; i < k; i++) {
		le = mine[i];
		lease_format_ip(le->ip, ip, sizeof(ip));
		lease_format_hex(le->hw, le->hw_len, mac, sizeof(mac));
		lease_format_time(le->ends, LEASE_TIME_TABLE, t, sizeof(t));
		name[0] = '\0';
		if (le->flags & LEASE_HAS_CLIENT_HOSTNAME)
			lease_vis(name, sizeof(name), le->client_hostname,
			    strlen(le->client_hostname), LEASE_VIS_SPACE);
		printf("  %3zu  %-15s  %s  until %s UTC  %s\n", i + 1, ip, mac,
		    t, name);
	}
	putchar('\n');
	snprintf(q, sizeof(q), "Which lease, 1 to %zu", k);
	for (;;) {
		if ((a = ask(q, NULL)) == NULL)
			stopped();
		if ((choice = answer_number(a, k)) != 0)
			break;
		refused("give the number at the start of a line above");
	}
	le = mine[choice - 1];
	free(mine);
	return le;
}

/*
 * With more than one subnet: list them with their free addresses outside
 * the ranges, and ask which one; the default is the subnet of the client's
 * lease le, or else the first with a free address.
 */
static size_t
pick_subnet(const struct add_ctx *x, const struct lease *le,
    int take_default)
{
	const struct conf_list *c = x->c;
	char label[64], q[64], d[16], *a;
	int64_t *nfree;
	size_t i, def = c->nsubnet, here = c->nsubnet;
	size_t choice;

	if ((nfree = calloc(c->nsubnet, sizeof(*nfree))) == NULL)
		die("%s", strerror(errno));
	if (le != NULL)
		here = subnet_index(c, le->ip);
	printf("\nSubnets:\n\n");
	for (i = 0; i < c->nsubnet; i++) {
		nfree[i] = add_free_count(x, i);
		label_of(&c->subnet[i], label, sizeof(label));
		snprintf(q, sizeof(q), "(line %zu)", c->subnet[i].line);
		printf("  %3zu  %-26s %-12s ", i + 1, label + 7, q);
		if (nfree[i] < 0)
			fputs("no address suggested: its netmask is no prefix",
			    stdout);
		else
			printf("%lld free outside the ranges",
			    (long long)nfree[i]);
		printf("%s\n", i == here ? "; its lease is here" : "");
		if (def == c->nsubnet && nfree[i] > 0)
			def = i;
	}
	putchar('\n');
	if (here < c->nsubnet && nfree[here] > 0)
		def = here;
	d[0] = '\0';
	if (def < c->nsubnet)
		snprintf(d, sizeof(d), "%zu", def + 1);
	snprintf(q, sizeof(q), "Subnet, 1 to %zu", c->nsubnet);
	a = first_answer(NULL, take_default, d);
	for (;;) {
		if (a == NULL && (a = ask(q, d)) == NULL)
			stopped();
		if ((choice = answer_number(a, c->nsubnet)) == 0)
			refused("give the number at the start of a line above");
		else if (nfree[choice - 1] == 0)
			refused("that subnet has no free address outside its "
			    "ranges");
		else
			break;
		a = NULL;
	}
	free(nfree);
	return (size_t)choice - 1;
}

/* One run of add: the options, the files, and the host as it is built. */
struct add_run {
	const char		*conf_file;
	const char		*leases_file;
	const char		*opt_ip;
	const char		*opt_mac;
	const char		*opt_name;
	int			 no_test;
	int			 from_lease;
	int			 no_ask;
	struct save		 sv;
	struct conf_list	*c;
	struct lease_list	*l;
	uint32_t		 local[LOCAL_MAX];	/* this machine's */
	struct add_ctx		 x;		/* c, l, the time, local */
	const struct lease	*le;		/* the client's, or NULL */
	struct add_entry	 e;
	struct add_place	 place;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct add_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":DLf:hi:l:m:n:y")) != -1) {
		switch (ch) {
		case 'D':
			r->no_test = 1;
			break;
		case 'L':
			r->from_lease = 1;
			break;
		case 'f':
			r->conf_file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'i':
			r->opt_ip = optarg;
			break;
		case 'l':
			r->leases_file = optarg;
			break;
		case 'm':
			r->opt_mac = optarg;
			break;
		case 'n':
			r->opt_name = optarg;
			break;
		case 'y':
			r->no_ask = 1;
			break;
		case ':':
			die_usage(usage_add, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_add, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_add, "unexpected argument \"%s\"",
		    argv[optind]);
	if (r->from_lease && r->opt_mac != NULL)
		die_usage(usage_add, "-L and -m cannot be combined");
	return 0;
}

/* The file, which must have no problems, the leases, and the time. */
static void
load(struct add_run *r)
{
	FILE *lf = NULL;

	/* Before the sandbox: getifaddrs(3) needs the "route" promise. */
	r->x.nself = local_addresses(r->local, LOCAL_MAX);
	r->x.self = r->local;
	save_open(&r->sv, r->conf_file, "add", r->leases_file, &lf);
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(r->sv.text, r->sv.len, r->c) == -1)
		die("%s: %s", r->conf_file, strerror(errno));
	if (r->c->problems_total > 0) {
		print_problems(r->conf_file, r->c->problems, r->c->nproblems,
		    r->c->problems_total);
		die("%s has problems: fix them before adding a host",
		    r->conf_file);
	}
	r->l = load_leases(lf, r->leases_file);
	r->x.c = r->c;
	r->x.l = r->l;
	r->x.now = (int64_t)time(NULL);
}

/* "It has an active lease on ADDRESS until TIME", and what it is called. */
static void
show_lease(const struct lease *le)
{
	char t[LEASE_TIME_BUFSZ], ip[LEASE_IP_BUFSZ];
	char name[4 * LEASE_NAME_MAX + 1];

	lease_format_ip(le->ip, ip, sizeof(ip));
	lease_format_time(le->ends, LEASE_TIME_TABLE, t, sizeof(t));
	printf("  It has an active lease on %s until %s UTC", ip, t);
	if (le->flags & LEASE_HAS_CLIENT_HOSTNAME) {
		lease_vis(name, sizeof(name), le->client_hostname,
		    strlen(le->client_hostname), LEASE_VIS_SPACE);
		printf(",\n  calling itself \"%s\"", name);
	}
	printf(".\n");
}

/* The MAC address: from the list of leases with -L, or -m, or asked. */
static void
ask_mac(struct add_run *r)
{
	char why[ADD_WHY_LEN], *a = (char *)(uintptr_t)r->opt_mac;

	if (r->from_lease) {
		r->le = pick_lease(&r->x);
		memcpy(r->e.hw, r->le->hw, 6);
		return;
	}
	for (;;) {
		if (a == NULL && (a = ask("MAC address", NULL)) == NULL)
			stopped();
		if (add_check_mac(r->c, a, r->e.hw, why, sizeof(why)) == 0)
			break;
		refused(why);
		a = NULL;
	}
	if ((r->le = add_lease_of(r->l, r->x.now, r->e.hw)) != NULL)
		show_lease(r->le);
}

/* The host name; the default is made from what the client calls itself. */
static void
ask_name(struct add_run *r)
{
	char why[ADD_WHY_LEN], def[CONF_NAME_MAX + 1], *a;

	def[0] = '\0';
	if (r->le != NULL && (r->le->flags & LEASE_HAS_CLIENT_HOSTNAME)) {
		add_name_from(r->le->client_hostname, def, sizeof(def));
		if (add_check_name(r->c, def, why, sizeof(why)) == -1)
			def[0] = '\0';
	}
	a = first_answer(r->opt_name, r->no_ask, def);
	for (;;) {
		if (a == NULL && (a = ask("Host name", def)) == NULL)
			stopped();
		if (add_check_name(r->c, a, why, sizeof(why)) == 0)
			break;
		refused(why);
		a = NULL;
	}
	snprintf(r->e.name, sizeof(r->e.name), "%s", a);
}

/* The subnet if there is a choice, then an address outside the ranges. */
static void
ask_ip(struct add_run *r)
{
	const struct conf_subnet *in = NULL;
	char why[ADD_WHY_LEN], def[LEASE_IP_BUFSZ], *a;
	uint32_t ip;

	def[0] = '\0';
	if (r->opt_ip == NULL && r->c->nsubnet > 1) {
		size_t k = pick_subnet(&r->x, r->le, r->no_ask);

		in = &r->c->subnet[k];
		if (add_suggest_in(&r->x, k, &ip) == 0)
			lease_format_ip(ip, def, sizeof(def));
	} else if (add_suggest_ip(&r->x, r->le != NULL ? r->le->ip : 0,
	    &ip) == 0)
		lease_format_ip(ip, def, sizeof(def));
	a = first_answer(r->opt_ip, r->no_ask, def);
	for (;;) {
		if (a == NULL && (a = ask("IP address", def)) == NULL)
			stopped();
		if (add_check_ip(&r->x, r->e.hw, in, a, &r->e.ip, why,
		    sizeof(why)) == 0)
			break;
		refused(why);
		a = NULL;
	}
}

/* option host-name: the name the client is told, or none. */
static void
ask_host_name(struct add_run *r)
{
	char why[ADD_WHY_LEN], *a;

	a = first_answer(NULL, r->no_ask, r->e.name);
	for (;;) {
		if (a == NULL && (a = ask("Name the client is told (option "
		    "host-name; - for none)", r->e.name)) == NULL)
			stopped();
		if (strcmp(a, "-") == 0) {
			r->e.host_name[0] = '\0';
			return;
		}
		if (add_check_host_name(a, why, sizeof(why)) == 0) {
			snprintf(r->e.host_name, sizeof(r->e.host_name), "%s",
			    a);
			return;
		}
		refused(why);
		a = NULL;
	}
}

/*
 * The default for option ntp-servers when the file gives none: this
 * machine's own address on subnet s, which runs ntpd on OpenBSD; else
 * "none".
 */
static void
local_ntp(const struct add_run *r, const struct conf_subnet *s, char *def,
    size_t size)
{
	uint32_t net = s->net & s->mask;
	size_t i;

	snprintf(def, size, "none");
	for (i = 0; i < r->x.nself; i++)
		if ((r->local[i] & s->mask) == net && r->local[i] != net &&
		    r->local[i] != (net | ~s->mask)) {
			lease_format_ip(r->local[i], def, size);
			return;
		}
}

/* option ntp-servers: usually the file gives them, and this is "none". */
static void
ask_ntp(struct add_run *r)
{
	const struct conf_subnet *s = &r->c->subnet[r->place.subnet];
	const char *has, *from = NULL;
	char why[ADD_WHY_LEN], def[CONF_NAME_MAX + 1], q[128], *a;
	int names;

	if ((has = conf_subnet_ntp(r->c, s, &from)) != NULL) {
		/* The default says what the host gets without its own. */
		snprintf(def, sizeof(def), "use the %s's: %s", from, has);
		snprintf(q, sizeof(q), "NTP servers for this host only "
		    "(option ntp-servers; the %s gives its own)", from);
	} else {
		snprintf(q, sizeof(q), "NTP servers (option ntp-servers; - "
		    "for none)");
		local_ntp(r, s, def, sizeof(def));
		printf("  Nothing in the file gives NTP servers to this "
		    "subnet.\n");
		if (strcmp(def, "none") != 0)
			printf("  This machine is %s there; pool.ntp.org also "
			    "works.\n", def);
		else
			printf("  An address, or a name such as pool.ntp.org, "
			    "works.\n");
	}
	a = first_answer(NULL, r->no_ask, def);
	for (;;) {
		if (a == NULL && (a = ask(q, def)) == NULL)
			stopped();
		if (strcmp(a, "none") == 0 || strcmp(a, "-") == 0 ||
		    (has != NULL && strcmp(a, def) == 0)) {
			r->e.nntp = 0;
			return;
		}
		if (add_check_ntp(a, r->e.ntp, &r->e.nntp, &names, why,
		    sizeof(why)) == 0) {
			if (names)
				printf("  dhcpd looks names up when it starts, "
				    "and does not start\n  if it cannot.\n");
			return;
		}
		refused(why);
		a = NULL;
	}
}

/*
 * The new host must add no problems on its own lines.  The file is
 * checked alone: the client's own dynamic lease is expected until it
 * renews, and leases of other clients were checked with the address.
 */
static void
check_new(const struct add_run *r, const struct conf_list *nc,
    const char *block)
{
	struct findings found;
	size_t i, nlines = 0;
	int bad = 0;

	for (i = 0; block[i] != '\0'; i++)
		nlines += block[i] == '\n';
	memset(&found, 0, sizeof(found));
	if (check_run(nc, NULL, r->leases_file, r->x.now, 0, &found) == -1)
		die("%s", strerror(errno));
	for (i = 0; i < found.n; i++)
		if (found.v[i].line >= r->place.line &&
		    found.v[i].line < r->place.line + nlines) {
			printf("  %s\n", found.v[i].msg);
			bad = 1;
		}
	check_free(&found);
	if (bad)
		die("the new host would have the problems above: nothing was "
		    "changed");
}

/*
 * The new text, with its length in *len, and in *block the host block
 * it adds.  It must read back cleanly with one host more.
 */
static char *
new_text(struct add_run *r, size_t *len, char **block)
{
	struct conf_list *nc;
	char *text;

	if ((text = add_insert(r->sv.text, r->sv.len, &r->e, &r->place,
	    len)) == NULL || (*block = add_block(&r->e, &r->place)) == NULL)
		die("%s", strerror(errno));
	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(text, *len, nc) == -1)
		die("%s", strerror(errno));
	if (nc->problems_total > 0 || nc->n != r->c->n + 1) {
		print_problems("the new file", nc->problems, nc->nproblems,
		    nc->problems_total);
		die("the new host block would not read back: nothing was "
		    "changed");
	}
	check_new(r, nc, *block);
	conf_list_free(nc);
	free(nc);
	return text;
}

/* Where the block goes, and, without -y, whether to add it. */
static void
show_place(const struct add_run *r, const char *block)
{
	const struct conf_subnet *s = &r->c->subnet[r->place.subnet];
	char label[64];

	label_of(s, label, sizeof(label));
	printf("\nIt goes in %s (line %zu),", label, s->line);
	if (r->place.after != NULL)
		printf("\nafter host %s (line %zu),", r->place.after->name,
		    r->place.after->line);
	printf(" at line %zu:\n\n%s\n", r->place.line, block);
	if (!r->no_ask) {
		char q[PATH_MAX + 32];

		snprintf(q, sizeof(q), "Add it to %s? [y/N]", r->conf_file);
		if (!ask_yes(q))
			stopped();
	}
}

/* Save the new text, say what changed, offer to restart dhcpd. */
static void
save_and_restart(struct add_run *r, const char *text, size_t len)
{
	char mac[3 * 6];

	save_replace(&r->sv, text, len, r->no_test);
	lease_format_hex(r->e.hw, 6, mac, sizeof(mac));
	printf("\nAdded host %s (%s) to %s.\n", r->e.name, mac,
	    r->conf_file);
	printf("The previous version is %s.\n", r->sv.backup);
	if (r->le != NULL && r->le->ip != r->e.ip) {
		char old[LEASE_IP_BUFSZ], new[LEASE_IP_BUFSZ];

		lease_format_ip(r->le->ip, old, sizeof(old));
		lease_format_ip(r->e.ip, new, sizeof(new));
		printf("\nIt keeps %s until it renews its lease or "
		    "reconnects;\nthen it gets %s.\n", old, new);
	}
	save_offer_restart(&r->sv, "dhcpd is running with the new host.");
}

int
cmd_add(int argc, char *argv[])
{
	struct add_run r;
	char why[ADD_WHY_LEN], *text, *block;
	size_t len;

	memset(&r, 0, sizeof(r));
	r.conf_file = SAVE_CONF;
	r.leases_file = DEFAULT_LEASES;
	if (options(&r, argc, argv) == 1)
		return 0;
	load(&r);
	ask_mac(&r);
	ask_name(&r);
	ask_ip(&r);
	ask_host_name(&r);
	if (add_find_place(r.sv.text, r.sv.len, r.c, r.e.ip, &r.place, why,
	    sizeof(why)) == -1)
		die("%s", why);
	ask_ntp(&r);
	text = new_text(&r, &len, &block);
	show_place(&r, block);
	save_and_restart(&r, text, len);

	free(block);
	free(text);
	free(r.sv.text);
	conf_list_free(r.c);
	free(r.c);
	lease_list_free(r.l);
	free(r.l);
	return 0;
}
