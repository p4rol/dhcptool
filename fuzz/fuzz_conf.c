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
 * Fuzz the dhcpd.conf reader and the hosts reports.  For any input:
 *  - problems and hosts point at lines that exist; hosts are in file order;
 *  - every host kept is within the limits of struct conf_host, and its
 *    names are ones the reader accepts;
 *  - writing the hosts back as host blocks and reading them again gives the
 *    same hosts and no problems;
 *  - the table and the CSV are printable ASCII, one line per host plus the
 *    header, in both orders;
 *  - the checks, alone and with the input also read as a lease file, give
 *    findings in line order that point at lines that exist;
 *  - a host's host-name is usable, or empty with a reason, or absent; the
 *    export is "ADDRESS<tab>NAME" lines of those names, no line twice, and
 *    every host it leaves out has a note;
 *  - a host's own filename and next-server statements lie inside its block;
 *    giving the first and the last host of a file without problems a boot
 *    file, then taking it away, changes only that host's boot file and
 *    boot server; the boot tables and export netboot are printable ASCII.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "check.h"
#include "conf.h"
#include "export.h"
#include "hosts.h"
#include "lease.h"
#include "netboot.h"
#include "subnets.h"
#include "remove.h"
#include "tidy.h"

#define NOW	1767225600LL	/* 2026-01-01 00:00:00 UTC */

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static void
require(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_conf: %s\n", what);
		abort();
	}
}

static int
terminated(const char *s, size_t size)
{
	return memchr(s, '\0', size) != NULL;
}

static int
name_ok(const char *s)
{
	size_t i, n = strlen(s);

	if (n == 0 || n > CONF_NAME_MAX || s[0] == '.' || s[n - 1] == '.' ||
	    strstr(s, "..") != NULL)
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' &&
		    s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') ||
		    s[i] == '-' || s[i] == '_' || s[i] == '.'))
			return 0;
	return 1;
}

/* One word of printable ASCII without '#': a hosts(5) name. */
static int
hosts_word(const char *s, size_t n)
{
	size_t i;

	if (n == 0 || n > CONF_NAME_MAX)
		return 0;
	for (i = 0; i < n; i++)
		if ((unsigned char)s[i] <= ' ' || (unsigned char)s[i] >= 0x7f ||
		    s[i] == '#')
			return 0;
	return 1;
}

static void
check_host_name(const struct conf_host *h)
{
	require(terminated(h->host_name, sizeof(h->host_name)),
	    "host_name not terminated");
	require(h->host_name_from >= CONF_HN_NONE &&
	    h->host_name_from <= CONF_HN_DECL, "host_name_from");
	if (h->host_name_from == CONF_HN_NONE)
		require(h->host_name[0] == '\0' && h->host_name_bad == NULL,
		    "a host-name from nowhere");
	else if (h->host_name_bad != NULL)
		require(h->host_name[0] == '\0', "a bad host-name kept");
	else
		require(hosts_word(h->host_name, strlen(h->host_name)),
		    "a host-name that is not one word");
	if (h->host_name_from == CONF_HN_DECL)
		require(strcmp(h->host_name, h->name) == 0,
		    "use-host-decl-names gave another name");
}

static void
check_export(const struct conf_list *c)
{
	struct export_notes notes;
	char *buf = NULL, *p, *nl, *tab, *q, *qe;
	size_t i, j, len = 0, lines = 0, addrs = 0, named = 0;
	uint32_t ip;
	FILE *f;

	memset(&notes, 0, sizeof(notes));
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	require(export_hosts(f, c, &notes) == 0, "export failed");
	require(fclose(f) == 0, "close failed");
	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];
		size_t ips = 0;

		for (j = 0; j < h->naddr; j++)
			ips += h->addr[j].name[0] == '\0';
		if (h->host_name[0] != '\0') {
			addrs += ips;
			named += ips > 0;
		}
	}
	for (p = buf; p < buf + len; p = nl + 1) {
		const char *name;
		int found = 0;

		require((nl = memchr(p, '\n', (size_t)(buf + len - p))) != NULL,
		    "export line without a newline");
		require((tab = memchr(p, '\t', (size_t)(nl - p))) != NULL,
		    "export line without a tab");
		require(lease_parse_ip(p, (size_t)(tab - p), &ip) == 0,
		    "export line without an address");
		name = tab + 1;
		require(hosts_word(name, (size_t)(nl - name)), "export name");
		for (i = 0; i < c->n && !found; i++)
			for (j = 0; j < c->v[i].naddr && !found; j++)
				found = c->v[i].addr[j].name[0] == '\0' &&
				    c->v[i].addr[j].ip == ip &&
				    strlen(c->v[i].host_name) ==
				    (size_t)(nl - name) &&
				    memcmp(c->v[i].host_name, name,
				    (size_t)(nl - name)) == 0;
		require(found, "export line that no host gives");
		/* No line twice: compare it with every later line. */
		for (q = nl + 1; q < buf + len; q = qe + 1) {
			qe = memchr(q, '\n', (size_t)(buf + len - q));
			if (qe == NULL)
				break;
			require(qe - q != nl - p ||
			    memcmp(q, p, (size_t)(nl - p)) != 0,
			    "export line twice");
		}
		lines++;
	}
	require(lines <= addrs, "more export lines than addresses");
	require(named == 0 || lines > 0, "named hosts but no export lines");
	/* Every host left out, or address of one, has a note. */
	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];
		int out = h->naddr == 0 || h->host_name[0] == '\0', noted = 0;

		for (j = 0; j < h->naddr && !out; j++)
			out = h->addr[j].name[0] != '\0';
		for (j = 0; j < notes.n && out && !noted; j++)
			noted = notes.v[j].line == h->line &&
			    strstr(notes.v[j].msg, h->name) != NULL;
		require(!out || noted, "a host left out without a note");
	}
	for (i = 0; i < notes.n; i++)
		require(terminated(notes.v[i].msg, sizeof(notes.v[i].msg)) &&
		    notes.v[i].msg[0] != '\0', "bad note");
	export_notes_free(&notes);
	free(buf);
}

static void
check_report(const struct conf_list *c, int order, int csv)
{
	const struct conf_host **v;
	char *buf = NULL;
	size_t i, n, len = 0, lines = 0;
	FILE *f;

	require(hosts_sort(c, order, &v, &n) == 0, "sort failed");
	require(n == c->n, "sort lost hosts");
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	require((csv ? hosts_csv(f, v, n) : hosts_table(f, v, n)) == 0,
	    "report failed");
	require(fclose(f) == 0, "close failed");
	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)buf[i];

		require(ch == '\n' || (ch >= 0x20 && ch < 0x7f),
		    "report not printable ASCII");
		lines += ch == '\n';
	}
	require(lines == n + 1, "report line count");
	free(buf);
	free(v);
}

static void
check_findings(const struct findings *f, size_t lines)
{
	size_t i;

	for (i = 0; i < f->n; i++) {
		require(f->v[i].line >= 1 && f->v[i].line <= lines,
		    "finding line out of range");
		require(i == 0 || f->v[i - 1].line <= f->v[i].line,
		    "findings out of order");
		require(terminated(f->v[i].msg, sizeof(f->v[i].msg)) &&
		    f->v[i].msg[0] != '\0', "finding message");
	}
}

/* Counts add up, and the table and CSV are printable ASCII. */
static void
check_subnets(const struct conf_list *c, const struct lease_list *l)
{
	struct subnet_stat *st;
	char *buf = NULL;
	size_t i, n, len = 0;
	FILE *f;

	require(subnets_stats(c, l, NOW, &st, &n) == 0, "subnets failed");
	require(n == c->nsubnet, "subnet count");
	for (i = 0; i < n; i++) {
		require(st[i].range <= st[i].size, "range larger than subnet");
		require(st[i].leased + st[i].abandoned + st[i].free ==
		    st[i].range, "leased + abandoned + free != range");
		require(st[i].fixed <= st[i].size &&
		    st[i].unused <= st[i].size - st[i].range, "unused");
		require(st[i].size >= 1 && st[i].size <= 4294967294ULL,
		    "size");
		require(i == 0 || st[i - 1].s->share <= st[i].s->share,
		    "shared networks not together");
		require(l != NULL || (st[i].leased == 0 && st[i].outside == 0),
		    "leases counted without leases");
	}
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	require(subnets_table(f, st, n, l != NULL) == 0, "table failed");
	subnets_csv(f, st, n, l != NULL);
	require(fclose(f) == 0, "close failed");
	for (i = 0; i < len; i++)
		require(buf[i] == '\n' || (buf[i] >= 0x20 && buf[i] < 0x7f),
		    "subnets output not printable ASCII");
	free(buf);
	free(st);
}

/*
 * Adding a host at the suggested address to a file without problems: the
 * new text reads back without problems, with the host on the line the
 * place gave, and check finds nothing on that line.
 */
static void
check_add(const struct conf_list *c, const uint8_t *data, size_t size)
{
	struct add_entry e;
	struct add_place p;
	struct conf_list *r;
	struct findings f;
	const struct add_ctx x = { c, NULL, NOW, NULL, 0 };
	char why[ADD_WHY_LEN], *out;
	size_t i, len;
	int found = 0;

	if (c->problems_total != 0)
		return;
	memset(&e, 0, sizeof(e));
	snprintf(e.name, sizeof(e.name), "fuzz-new-host");
	snprintf(e.host_name, sizeof(e.host_name), "fuzz new host");
	e.hw[0] = 0x02;
	e.hw[5] = 0x99;
	if (add_check_name(c, e.name, why, sizeof(why)) == -1 ||
	    add_check_mac(c, "02:00:00:00:00:99", e.hw, why,
	    sizeof(why)) == -1 ||
	    add_suggest_ip(&x, 0, &e.ip) == -1)
		return;
	lease_format_ip(e.ip, e.ntp[0], sizeof(e.ntp[0]));
	e.nntp = 1;
	require(add_find_place((const char *)data, size, c, e.ip, &p, why,
	    sizeof(why)) == 0, "no place for a suggested address");
	out = add_insert((const char *)data, size, &e, &p, &len);
	require(out != NULL, "insert failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(out, len, r) == 0, "parse after add failed");
	if (r->problems_total != 0)
		fprintf(stderr, "after add: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "problems after add");
	require(r->n == c->n + 1, "host count after add");
	for (i = 0; i < r->n; i++)
		if (strcmp(r->v[i].name, e.name) == 0) {
			found++;
			require(r->v[i].line == p.line,
			    "new host not on its line");
			require(r->v[i].naddr == 1 &&
			    r->v[i].addr[0].ip == e.ip &&
			    r->v[i].hw_len == 6 &&
			    memcmp(r->v[i].hw, e.hw, 6) == 0,
			    "new host differs");
		}
	require(found == 1, "new host not found once");
	memset(&f, 0, sizeof(f));
	require(check_run(r, NULL, "leases", NOW, 0, &f) == 0, "check failed");
	for (i = 0; i < f.n; i++) {
		if (f.v[i].line == p.line)
			fprintf(stderr, "after add: %s\n", f.v[i].msg);
		require(f.v[i].line != p.line,
		    "check finds the new host wrong");
	}
	check_free(&f);
	conf_list_free(r);
	free(r);
	free(out);
}

/*
 * tidy: the same lines and tokens, the same hosts and problems, and a
 * second tidy changes nothing.
 */
static void
check_tidy(const struct conf_list *c, const uint8_t *data, size_t size)
{
	struct tidy t, again;
	struct conf_list *r;

	require(tidy_run((const char *)data, size, &t) == 0, "tidy failed");
	require(tidy_same_lines((const char *)data, size, t.text, t.len),
	    "tidy changed a line's text");
	require(conf_same_tokens((const char *)data, size, t.text, t.len),
	    "tidy changed the tokens");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(t.text, t.len, r) == 0, "parse after tidy failed");
	require(r->n == c->n && r->nsubnet == c->nsubnet &&
	    r->problems_total == c->problems_total, "tidy changed the meaning");
	require(tidy_run(t.text, t.len, &again) == 0 && again.nlines == 0 &&
	    again.len == t.len && memcmp(again.text, t.text, t.len) == 0,
	    "a second tidy changed something");
	tidy_free(&again);
	tidy_free(&t);
	conf_list_free(r);
	free(r);
}

/*
 * remove: taking out the first or the last host of a file without
 * problems leaves a file without problems, every other host unchanged.
 */
static void
check_remove_one(const struct conf_list *c, size_t which, const uint8_t *data,
    size_t size)
{
	struct remove_span sp;
	struct conf_list *r;
	char *out;
	size_t len, i, k = 0;

	remove_span((const char *)data, size, &c->v[which], &sp);
	require(sp.off + sp.len <= size && sp.first_line <= sp.last_line,
	    "remove span out of the text");
	out = remove_apply((const char *)data, size, &sp, &len);
	require(out != NULL, "remove failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(out, len, r) == 0, "parse after remove failed");
	if (r->problems_total != 0)
		fprintf(stderr, "after remove: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "problems after remove");
	require(r->n + 1 == c->n && r->nsubnet == c->nsubnet,
	    "remove changed the count of hosts or subnets");
	for (i = 0; i < c->n; i++)
		if (i != which)
			require(conf_host_equal(&c->v[i], &r->v[k++]),
			    "remove changed another host");
	conf_list_free(r);
	free(r);
	free(out);
}

static void
check_remove(const struct conf_list *c, const uint8_t *data, size_t size)
{
	if (c->problems_total != 0 || c->n == 0)
		return;
	check_remove_one(c, 0, data, size);
	if (c->n > 1)
		check_remove_one(c, c->n - 1, data, size);
}

/*
 * netboot on host which: give it a boot file, read the text back and
 * verify it; then take the boot file away again and verify that.
 */
static void
check_netboot_one(const struct conf_list *c, size_t which,
    const uint8_t *data, size_t size)
{
	struct conf_list *r, *r2;
	const char *wrong;
	char *out, *off;
	size_t len, len2;

	if (c->v[which].nboot_stmt > CONF_BOOT_STMTS)
		return;
	out = netboot_apply((const char *)data, size, &c->v[which],
	    "fuzz/boot.efi", "10.0.0.1", &len);
	require(out != NULL, "netboot failed");
	if ((r = calloc(1, sizeof(*r))) == NULL ||
	    (r2 = calloc(1, sizeof(*r2))) == NULL)
		abort();
	require(conf_parse(out, len, r) == 0, "parse after netboot failed");
	wrong = netboot_verify(c, which, r, "fuzz/boot.efi", "10.0.0.1");
	if (wrong != NULL)
		fprintf(stderr, "after netboot: %s\n", wrong);
	require(wrong == NULL, "netboot changed something else");
	off = netboot_apply(out, len, &r->v[which], NULL, NULL, &len2);
	require(off != NULL, "netboot off failed");
	require(conf_parse(off, len2, r2) == 0, "parse after off failed");
	wrong = netboot_verify(r, which, r2, NULL, NULL);
	if (wrong != NULL)
		fprintf(stderr, "after netboot off: %s\n", wrong);
	require(wrong == NULL, "netboot off changed something else");
	conf_list_free(r);
	conf_list_free(r2);
	free(r);
	free(r2);
	free(out);
	free(off);
}

/* The boot table, CSV and export netboot: printable ASCII lines. */
static void
check_boot_output(const struct conf_list *c)
{
	const struct conf_host **v;
	struct export_notes notes;
	char *buf = NULL;
	size_t i, n, len = 0;
	FILE *f;

	require(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0, "sort failed");
	memset(&notes, 0, sizeof(notes));
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	require(hosts_boot_table(f, v, n) == 0 && hosts_boot_csv(f, v, n) == 0,
	    "boot report failed");
	require(export_netboot(f, c, &notes) == 0, "export netboot failed");
	require(fclose(f) == 0, "close failed");
	for (i = 0; i < len; i++)
		require(buf[i] == '\n' || buf[i] == '\t' ||
		    (buf[i] >= 0x20 && buf[i] < 0x7f),
		    "boot output not printable ASCII");
	export_notes_free(&notes);
	free(buf);
	free(v);
}

static void
check_netboot(const struct conf_list *c, const uint8_t *data, size_t size)
{
	size_t i, j;

	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];

		for (j = 0; j < h->nboot_stmt && j < CONF_BOOT_STMTS; j++)
			require(h->boot_stmt[j].off > h->start_off &&
			    h->boot_stmt[j].end < h->end_off &&
			    h->boot_stmt[j].off < h->boot_stmt[j].end &&
			    (j == 0 || h->boot_stmt[j - 1].end <=
			    h->boot_stmt[j].off), "boot statement span");
		require(terminated(h->filename, sizeof(h->filename)) &&
		    terminated(h->next_server, sizeof(h->next_server)),
		    "boot file or server not terminated");
	}
	check_boot_output(c);
	if (c->problems_total != 0 || c->n == 0)
		return;
	check_netboot_one(c, 0, data, size);
	if (c->n > 1)
		check_netboot_one(c, c->n - 1, data, size);
}

/* The checks alone, then with the same bytes read as a lease file. */
static void
run_checks(const struct conf_list *c, const uint8_t *data, size_t size,
    size_t lines)
{
	struct findings f;
	struct lease_list *l;

	memset(&f, 0, sizeof(f));
	require(check_run(c, NULL, "leases", NOW, 90, &f) == 0, "check failed");
	check_findings(&f, lines);
	check_free(&f);
	check_subnets(c, NULL);

	if ((l = calloc(1, sizeof(*l))) == NULL)
		abort();
	if (lease_parse((const char *)data, size, l) == 0) {
		require(check_run(c, l, "leases", NOW, 50, &f) == 0,
		    "check with leases failed");
		check_findings(&f, lines);
		check_free(&f);
		check_subnets(c, l);
	}
	lease_list_free(l);
	free(l);
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct conf_list *c, *r;
	size_t i, j, lines = 1, prev = 0;
	char *buf = NULL;
	size_t len = 0;
	FILE *f;

	for (i = 0; i < size; i++)
		if (data[i] == '\n')
			lines++;

	if ((c = calloc(1, sizeof(*c))) == NULL)
		return 0;
	if (conf_parse((const char *)data, size, c) == -1) {
		conf_list_free(c);
		free(c);
		return 0;
	}

	require(c->nproblems == (c->problems_total < LEASE_PROBLEMS_MAX ?
	    c->problems_total : LEASE_PROBLEMS_MAX), "problem count");
	for (i = 0; i < c->nproblems; i++) {
		require(c->problems[i].line >= 1 &&
		    c->problems[i].line <= lines, "problem line out of range");
		require(terminated(c->problems[i].msg,
		    sizeof(c->problems[i].msg)), "problem not terminated");
		require(c->problems[i].msg[0] != '\0', "empty problem");
	}
	for (i = 0; i < c->n; i++) {
		const struct conf_host *h = &c->v[i];

		require(h->line >= 1 && h->line <= lines, "host line");
		require(h->line >= prev, "hosts out of file order");
		prev = h->line;
		require(terminated(h->name, sizeof(h->name)) &&
		    name_ok(h->name), "host name");
		require(h->hw_len <= LEASE_HW_MAX, "hw_len");
		require(terminated(h->hw_name, sizeof(h->hw_name)), "hw_name");
		require(h->hw_len == 0 || h->hw_name[0] == '\0',
		    "both a hardware address and a name");
		require((h->hw_type[0] != '\0') ==
		    (h->hw_len > 0 || h->hw_name[0] != '\0'),
		    "hardware type without address");
		require(h->hw_name[0] == '\0' || name_ok(h->hw_name),
		    "hardware name");
		require(h->naddr <= CONF_ADDR_MAX, "naddr");
		require((h->naddr == 0) == (h->addr == NULL), "addr");
		for (j = 0; j < h->naddr; j++)
			require(h->addr[j].name[0] == '\0' ||
			    name_ok(h->addr[j].name), "address name");
		check_host_name(h);
	}
	check_export(c);

	/* Round trip through host blocks. */
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	for (i = 0; i < c->n; i++)
		require(conf_write_host(f, &c->v[i]) == 0, "write failed");
	require(fclose(f) == 0, "close failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(buf, len, r) == 0, "re-read failed");
	if (r->problems_total != 0)
		fprintf(stderr, "re-read problem: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "re-read has problems");
	require(r->n == c->n, "re-read host count differs");
	for (i = 0; i < c->n; i++)
		require(conf_host_equal(&c->v[i], &r->v[i]),
		    "re-read host differs");

	check_report(c, HOSTS_BY_NAME, 0);
	check_report(c, HOSTS_BY_IP, 1);
	run_checks(c, data, size, lines);
	check_add(c, data, size);
	check_tidy(c, data, size);
	check_remove(c, data, size);
	check_netboot(c, data, size);

	free(buf);
	conf_list_free(r);
	free(r);
	conf_list_free(c);
	free(c);
	return 0;
}
