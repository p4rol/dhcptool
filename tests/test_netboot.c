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
 * Unit tests for netboot: how the reader follows filename and next-server,
 * the answers netboot takes, the text it writes, and what check, export
 * netboot and hosts -b make of a host that netboots.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/stat.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "conf.h"
#include "export.h"
#include "hosts.h"
#include "lease.h"
#include "netboot.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

#define CHECK_STR(a, b) do {						\
	const char *a_ = (a), *b_ = (b);				\
	checks++;							\
	if (strcmp(a_, b_) != 0) {					\
		failures++;						\
		fprintf(stderr, "%s:%d: got\n[%s]\nwanted\n[%s]\n",	\
		    __FILE__, __LINE__, a_, b_);			\
	}								\
} while (0)

#define NET	"subnet 10.0.0.0 netmask 255.255.255.0 {\n"

static struct conf_list *
parse(const char *text)
{
	struct conf_list *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1)
		exit(1);
	return c;
}

static void
done(struct conf_list *c)
{
	conf_list_free(c);
	free(c);
}

static const struct conf_host *
host(const struct conf_list *c, const char *name)
{
	size_t i;

	for (i = 0; i < c->n; i++)
		if (strcmp(c->v[i].name, name) == 0)
			return &c->v[i];
	fprintf(stderr, "no host %s\n", name);
	exit(1);
}

/* Own statements, and the last one counting. */
static void
test_read_own(void)
{
	struct conf_list *c = parse(NET
	    "\thost a {\n"
	    "\t\thardware ethernet 02:00:00:00:00:01;\n"
	    "\t\tfixed-address 10.0.0.5;\n"
	    "\t\tnext-server 10.0.0.1;\n"
	    "\t\tfilename \"bios/auto_install\";\n"
	    "\t}\n"
	    "\thost b { hardware ethernet 02:00:00:00:00:02; "
	    "filename \"x\"; filename \"y\"; next-server boot.example; }\n"
	    "\thost c { hardware ethernet 02:00:00:00:00:03; }\n"
	    "}\n");
	const struct conf_host *a = host(c, "a"), *b = host(c, "b");

	CHECK(c->problems_total == 0);
	CHECK(a->filename_from == CONF_BOOT_OWN);
	CHECK_STR(a->filename, "bios/auto_install");
	CHECK(a->filename_line == 6 && a->filename_bad == NULL);
	CHECK(a->next_server_from == CONF_BOOT_OWN);
	CHECK_STR(a->next_server, "10.0.0.1");
	CHECK(a->next_server_line == 5 && a->nboot_stmt == 2);
	CHECK(a->boot_stmt[0].line == 5 && a->boot_stmt[1].line == 6);
	CHECK_STR(b->filename, "y");
	CHECK_STR(b->next_server, "boot.example");
	CHECK(b->nboot_stmt == 3);
	CHECK(host(c, "c")->filename_from == CONF_BOOT_NONE &&
	    host(c, "c")->next_server_from == CONF_BOOT_NONE);
	CHECK(c->nboot_scope == 0);
	done(c);
}

/* Statement spans: the first token to just after the ";". */
static void
test_spans(void)
{
	const char *text =
	    "host a { next-server 10.0.0.1;  filename \"f\"; }\n";
	struct conf_list *c = parse(text);
	const struct conf_host *a = host(c, "a");

	CHECK(a->nboot_stmt == 2);
	CHECK(a->boot_stmt[0].off == 9 && a->boot_stmt[0].end == 30);
	CHECK(a->boot_stmt[1].off == 32 && a->boot_stmt[1].end == 45);
	done(c);
}

/* Inherited from the blocks around a host that open before it. */
static void
test_read_scope(void)
{
	struct conf_list *c = parse(
	    "next-server 10.0.0.1;\n"
	    "shared-network lan {\n"
	    "  filename \"shared\";\n"
	    "  " NET
	    "    filename \"sub\";\n"
	    "    group {\n"
	    "      filename \"grp\";\n"
	    "      host g { hardware ethernet 02:00:00:00:00:01; }\n"
	    "    }\n"
	    "    host s { hardware ethernet 02:00:00:00:00:02; }\n"
	    "    host o { hardware ethernet 02:00:00:00:00:03; "
	    "filename \"own\"; }\n"
	    "  }\n"
	    "}\n"
	    "host top { hardware ethernet 02:00:00:00:00:04; }\n"
	    "filename \"later\";\n");
	const struct conf_host *g = host(c, "g"), *s = host(c, "s");

	CHECK(c->problems_total == 0);
	CHECK_STR(g->filename, "grp");
	CHECK(g->filename_from == CONF_BOOT_SCOPE && g->filename_line == 7);
	CHECK_STR(g->next_server, "10.0.0.1");
	CHECK(g->next_server_from == CONF_BOOT_SCOPE && g->nboot_stmt == 0);
	CHECK_STR(s->filename, "sub");
	CHECK_STR(host(c, "o")->filename, "own");
	CHECK(host(c, "o")->filename_from == CONF_BOOT_OWN);
	/* A filename after a host does not reach it. */
	CHECK(host(c, "top")->filename_from == CONF_BOOT_NONE);
	CHECK(host(c, "top")->next_server_from == CONF_BOOT_SCOPE);

	CHECK(c->nboot_scope == 4);
	CHECK(c->boot_scope[0].kind == CONF_SCOPE_SHARED &&
	    c->boot_scope[0].line == 3 && c->boot_scope[0].block_line == 2);
	CHECK_STR(c->boot_scope[0].share_name, "lan");
	CHECK(c->boot_scope[1].kind == CONF_SCOPE_SUBNET &&
	    c->boot_scope[1].subnet == 0 && c->boot_scope[1].line == 5);
	CHECK(c->boot_scope[2].kind == CONF_SCOPE_GROUP);
	CHECK(c->boot_scope[3].kind == CONF_SCOPE_TOP &&
	    c->boot_scope[3].line == 15);
	CHECK_STR(c->boot_scope[3].filename, "later");
	done(c);
}

/* What dhcpd refuses is a problem; what TFTP cannot use is bad. */
static void
test_read_bad(void)
{
	static const char *refused[] = {
		"host a { filename bios/x; }\n",
		"host a { filename \"a\" \"b\"; }\n",
		"host a { filename; }\n",
		"filename x;\n",
		"host a { next-server \"10.0.0.1\"; }\n",
		"host a { next-server 1.2.3.4, 5.6.7.8; }\n",
		"host a { next-server; }\n",
		"host a { next-server 1.2.3; }\n",
		"next-server a..b;\n",
	};
	struct conf_list *c;
	size_t i;

	for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		c = parse(refused[i]);
		if (c->problems_total != 1)
			fprintf(stderr, "not refused: %s", refused[i]);
		CHECK(c->problems_total == 1);
		CHECK(c->n == 0 || c->v[0].nboot_stmt == 0);
		done(c);
	}
	c = parse("host a { filename \"\"; } host b { filename \"a b\"; }\n"
	    "host c { filename \"a\\\\b\"; } host d { FILENAME \"ok\"; }\n");
	CHECK(c->problems_total == 0 && c->n == 4);
	CHECK_STR(c->v[0].filename_bad, "is empty");
	CHECK(c->v[0].filename_from == CONF_BOOT_OWN);
	CHECK_STR(c->v[1].filename_bad,
	    "has blanks or bytes that are not printable ASCII");
	/* dhcpd drops a backslash and keeps the byte after it. */
	CHECK_STR(c->v[2].filename, "a\\b");
	CHECK(c->v[2].filename_bad == NULL);
	CHECK_STR(c->v[3].filename, "ok");
	done(c);
}

static void
test_answers(void)
{
	char why[NETBOOT_WHY_LEN], long_name[NETBOOT_FILE_MAX + 2];
	uint32_t ip;

	CHECK(netboot_check_file("bios/auto_install", why, sizeof(why)) == 0);
	CHECK(netboot_check_file("pxelinux.0", why, sizeof(why)) == 0);
	CHECK(netboot_check_file("", why, sizeof(why)) == -1);
	CHECK_STR(why, "give a file name");
	CHECK(netboot_check_file("a b", why, sizeof(why)) == -1);
	CHECK(netboot_check_file("a\"b", why, sizeof(why)) == -1);
	CHECK(netboot_check_file("a\\b", why, sizeof(why)) == -1);
	CHECK(netboot_check_file("a\tb", why, sizeof(why)) == -1);
	CHECK(netboot_check_file("caf\xc3\xa9", why, sizeof(why)) == -1);
	memset(long_name, 'a', NETBOOT_FILE_MAX);
	long_name[NETBOOT_FILE_MAX] = '\0';
	CHECK(netboot_check_file(long_name, why, sizeof(why)) == 0);
	long_name[NETBOOT_FILE_MAX] = 'a';
	long_name[NETBOOT_FILE_MAX + 1] = '\0';
	CHECK(netboot_check_file(long_name, why, sizeof(why)) == -1);

	CHECK(netboot_check_server("192.168.10.1", &ip, why,
	    sizeof(why)) == 0 && ip == 0xc0a80a01U);
	CHECK(netboot_check_server("boot.example", &ip, why,
	    sizeof(why)) == -1);
	CHECK(strstr(why, "looks names up") != NULL);
	CHECK(netboot_check_server("0.0.0.0", &ip, why, sizeof(why)) == -1);
	CHECK(netboot_check_server("255.255.255.255", &ip, why,
	    sizeof(why)) == -1);
	CHECK(netboot_check_server("10.0.0.256", &ip, why, sizeof(why)) == -1);
}

static void
test_default_server(void)
{
	struct conf_list *c = parse(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "  host in { hardware ethernet 02:00:00:00:00:01; }\n"
	    "}\n"
	    "subnet 10.1.0.0 netmask 255.255.255.0 { }\n"
	    "host far { fixed-address 10.1.0.9; }\n"
	    "host none { fixed-address 10.9.0.9; }\n");
	/* Network and broadcast addresses are never this machine's own. */
	const uint32_t self[] = { 0x0a000000U, 0x0a0100ffU, 0x0a000001U,
	    0x0a010001U };
	uint32_t ip = 0;

	CHECK(netboot_default_server(c, host(c, "in"), self, 4, &ip) == 0 &&
	    ip == 0x0a000001U);
	CHECK(netboot_default_server(c, host(c, "far"), self, 4, &ip) == 0 &&
	    ip == 0x0a010001U);
	CHECK(netboot_default_server(c, host(c, "none"), self, 4, &ip) == -1);
	CHECK(netboot_default_server(c, host(c, "in"), self, 2, &ip) == -1);
	done(c);
}

/*
 * netboot_apply() on the host called name, then netboot_verify(): the
 * result, which the caller frees.
 */
static char *
applied(const char *text, const char *name, const char *file,
    const char *server)
{
	struct conf_list *c = parse(text), *nc;
	const struct conf_host *h = host(c, name);
	const char *wrong;
	char *out;
	size_t len;

	out = netboot_apply(text, strlen(text), h, file, server, &len);
	CHECK(out != NULL);
	if (out == NULL)
		exit(1);
	CHECK(strlen(out) == len);
	nc = parse(out);
	wrong = netboot_verify(c, (size_t)(h - c->v), nc, file, server);
	if (wrong != NULL)
		fprintf(stderr, "verify: %s\n%s", wrong, out);
	CHECK(wrong == NULL);
	done(nc);
	done(c);
	return out;
}

static void
test_apply_lines(void)
{
	const char *text =
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "        host a {\n"
	    "                hardware ethernet 02:00:00:00:00:01;\n"
	    "                fixed-address 10.0.0.5;\n"
	    "        }\n"
	    "        host b { hardware ethernet 02:00:00:00:00:02; }\n"
	    "}\n";
	const char *set =
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "        host a {\n"
	    "                hardware ethernet 02:00:00:00:00:01;\n"
	    "                fixed-address 10.0.0.5;\n"
	    "                next-server 10.0.0.1;\n"
	    "                filename \"bios/auto_install\";\n"
	    "        }\n"
	    "        host b { hardware ethernet 02:00:00:00:00:02; }\n"
	    "}\n";
	char *out, *again, *off;

	out = applied(text, "a", "bios/auto_install", "10.0.0.1");
	CHECK_STR(out, set);
	/* The same again changes nothing. */
	again = applied(out, "a", "bios/auto_install", "10.0.0.1");
	CHECK_STR(again, set);
	free(again);
	/* Another file and server replace the old ones. */
	again = applied(out, "a", "uefi/auto_install", "10.0.0.2");
	CHECK(strstr(again, "bios") == NULL && strstr(again,
	    "                next-server 10.0.0.2;\n"
	    "                filename \"uefi/auto_install\";\n        }") !=
	    NULL);
	free(again);
	/* off takes both lines away, and gives back the original. */
	off = applied(out, "a", NULL, NULL);
	CHECK_STR(off, text);
	free(off);
	free(out);
}

static void
test_apply_layouts(void)
{
	char *out;

	/* A host on one line: before its "}". */
	out = applied("host b { hardware ethernet 02:00:00:00:00:02; }\n", "b",
	    "f", "10.0.0.1");
	CHECK_STR(out, "host b { hardware ethernet 02:00:00:00:00:02; "
	    "next-server 10.0.0.1; filename \"f\"; }\n");
	free(out);
	out = applied("host b { hardware ethernet 02:00:00:00:00:02; "
	    "next-server 10.0.0.1; filename \"f\"; }\n", "b", NULL, NULL);
	CHECK_STR(out, "host b { hardware ethernet 02:00:00:00:00:02; }\n");
	free(out);
	/* No blank before the "}". */
	out = applied("host b {hardware ethernet 02:00:00:00:00:02;}\n", "b",
	    "f", "10.0.0.1");
	CHECK_STR(out, "host b {hardware ethernet 02:00:00:00:00:02; "
	    "next-server 10.0.0.1; filename \"f\"; }\n");
	free(out);
	/* Tabs, CRLF, a comment after a statement, statements apart. */
	out = applied("host c {\r\n\tfilename \"old\"; # was\r\n"
	    "\thardware ethernet 02:00:00:00:00:03;\r\n"
	    "\tnext-server 10.0.0.9;\r\n}\r\n", "c", "new", "10.0.0.1");
	CHECK_STR(out, "host c {\r\n\thardware ethernet 02:00:00:00:00:03;"
	    "\r\n\tnext-server 10.0.0.1;\r\n\tfilename \"new\";\r\n}\r\n");
	free(out);
	/* No statement line to copy the indent from: one level in. */
	out = applied("  host d {\n  }\n", "d", "f", "10.0.0.1");
	CHECK_STR(out, "  host d {\n          next-server 10.0.0.1;\n"
	    "          filename \"f\";\n  }\n");
	free(out);
	out = applied("host e {\n}\n", "e", "f", "10.0.0.1");
	CHECK_STR(out, "host e {\n\tnext-server 10.0.0.1;\n\tfilename "
	    "\"f\";\n}\n");
	free(out);
	/* Only a next-server of its own: off takes it. */
	out = applied("host f {\n\tnext-server 10.0.0.1;\n}\n", "f", NULL,
	    NULL);
	CHECK_STR(out, "host f {\n}\n");
	free(out);
	/* An inherited boot file stays; the host's own goes. */
	out = applied("group { filename \"g\"; "
	    "host g { filename \"own\"; } }\n", "g", NULL, NULL);
	CHECK_STR(out, "group { filename \"g\"; host g { } }\n");
	free(out);
}

static void
test_verify(void)
{
	struct conf_list *c = parse("host a { } host b { filename \"x\"; }\n");
	struct conf_list *nc;

	/* The other host's boot file changed. */
	nc = parse("host a { next-server 10.0.0.1; filename \"f\"; } "
	    "host b { filename \"y\"; }\n");
	CHECK(netboot_verify(c, 0, nc, "f", "10.0.0.1") != NULL);
	done(nc);
	/* Not what was asked. */
	nc = parse("host a { next-server 10.0.0.1; filename \"g\"; } "
	    "host b { filename \"x\"; }\n");
	CHECK(netboot_verify(c, 0, nc, "f", "10.0.0.1") != NULL);
	done(nc);
	nc = parse("host a { next-server 10.0.0.1; filename \"f\"; } "
	    "host b { filename \"x\"; }\n");
	CHECK(netboot_verify(c, 0, nc, "f", "10.0.0.1") == NULL);
	CHECK(netboot_verify(c, 0, nc, NULL, NULL) != NULL);
	done(nc);
	/* A host went, or problems. */
	nc = parse("host a { next-server 10.0.0.1; filename \"f\"; }\n");
	CHECK(netboot_verify(c, 0, nc, "f", "10.0.0.1") != NULL);
	done(nc);
	nc = parse("host a { next-server 10.0.0.1; filename f; } "
	    "host b { filename \"x\"; }\n");
	CHECK(netboot_verify(c, 0, nc, "f", "10.0.0.1") != NULL);
	done(nc);
	done(c);
}

/* Findings of check_run() whose message holds what. */
static size_t
found(const struct findings *f, const char *what)
{
	size_t i, n = 0;

	for (i = 0; i < f->n; i++)
		n += strstr(f->v[i].msg, what) != NULL;
	return n;
}

static void
test_check_scope(void)
{
	struct conf_list *c = parse(
	    "filename \"top\";\n"
	    "shared-network lan {\n"
	    "  filename \"shared\";\n"
	    "  " NET
	    "    filename \"sub\";\n"
	    "    group { filename \"grp\"; host g { } }\n"
	    "    host h { filename \"own\"; }\n"
	    "  }\n"
	    "}\n");
	struct findings f;

	memset(&f, 0, sizeof(f));
	CHECK(check_run(c, NULL, "leases", 0, 0, &f) == 0);
	CHECK(found(&f, "is outside a host block") == 3);
	CHECK(f.n >= 3 && f.v[0].line == 1);
	CHECK_STR(f.v[0].msg, "filename \"top\" is outside a host block, so "
	    "every client of dhcpd gets it as its boot file");
	CHECK(f.n >= 3 && f.v[1].line == 3 && strstr(f.v[1].msg,
	    "every client in shared-network lan (line 2) gets") != NULL);
	CHECK(f.n >= 3 && f.v[2].line == 5 && strstr(f.v[2].msg,
	    "every client in subnet 10.0.0.0 netmask 255.255.255.0 (line 4) "
	    "gets") != NULL);
	CHECK(found(&f, "grp") == 0 && found(&f, "own") == 0);
	check_free(&f);
	done(c);
}

static void
touch(const char *dir, const char *name, mode_t mode)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if ((f = fopen(path, "w")) == NULL || fclose(f) != 0 ||
	    chmod(path, mode) == -1) {
		perror(path);
		exit(1);
	}
}

static void
test_check_tftp(void)
{
	char dir[] = "/tmp/test_netboot.XXXXXXXX", path[512];
	struct conf_list *c;
	struct findings f;

	if (mkdtemp(dir) == NULL) {
		perror("mkdtemp");
		exit(1);
	}
	snprintf(path, sizeof(path), "%s/bios", dir);
	if (mkdir(path, 0755) == -1) {
		perror(path);
		exit(1);
	}
	touch(dir, "undionly.kpxe", 0644);
	touch(dir, "secret", 0600);
	snprintf(path, sizeof(path), "%s/bios/auto_install", dir);
	if (symlink("../undionly.kpxe", path) == -1) {
		perror(path);
		exit(1);
	}
	c = parse(
	    "host ok { filename \"bios/auto_install\"; }\n"
	    "host slash { filename \"/undionly.kpxe\"; }\n"
	    "host gone { filename \"uefi/auto_install\"; }\n"
	    "host dir { filename \"bios\"; }\n"
	    "host hidden { filename \"secret\"; }\n"
	    "host none { }\n"
	    "group { filename \"nope\"; host inherits { } }\n");
	memset(&f, 0, sizeof(f));
	CHECK(check_tftp(c, dir, &f) == 0);
	CHECK(f.n == 4);
	CHECK(f.n == 4 && f.v[0].line == 3 && strstr(f.v[0].msg,
	    "host gone: boot file \"uefi/auto_install\" is not in") != NULL);
	CHECK(f.n == 4 && f.v[1].line == 4 &&
	    strstr(f.v[1].msg, "is not a file") != NULL);
	CHECK(f.n == 4 && f.v[2].line == 5 && strstr(f.v[2].msg,
	    "cannot be read by everyone, so tftpd does not send it") != NULL);
	CHECK(f.n == 4 && f.v[3].line == 7 &&
	    strstr(f.v[3].msg, "host inherits: boot file \"nope\"") != NULL);
	check_free(&f);
	done(c);

	snprintf(path, sizeof(path), "%s/bios/auto_install", dir);
	unlink(path);
	snprintf(path, sizeof(path), "%s/bios", dir);
	rmdir(path);
	snprintf(path, sizeof(path), "%s/undionly.kpxe", dir);
	unlink(path);
	snprintf(path, sizeof(path), "%s/secret", dir);
	unlink(path);
	rmdir(dir);
}

/* What fn writes for text, and its notes joined, one per line. */
static char *
written(const char *text, int boot_table, char **notes_out)
{
	struct conf_list *c = parse(text);
	struct export_notes notes;
	const struct conf_host **v;
	char *buf = NULL, *nbuf = NULL;
	size_t len = 0, nlen = 0, i, k = 0, n;
	FILE *f, *nf;

	memset(&notes, 0, sizeof(notes));
	if ((f = open_memstream(&buf, &len)) == NULL ||
	    (nf = open_memstream(&nbuf, &nlen)) == NULL)
		exit(1);
	if (boot_table == 0)
		CHECK(export_netboot(f, c, &notes) == 0);
	else {
		CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0);
		for (i = 0; i < n; i++)
			if (v[i]->filename_from != CONF_BOOT_NONE)
				v[k++] = v[i];
		CHECK((boot_table == 1 ? hosts_boot_table(f, v, k) :
		    hosts_boot_csv(f, v, k)) == 0);
		free(v);
	}
	for (i = 0; i < notes.n; i++)
		fprintf(nf, "%zu: %s\n", notes.v[i].line, notes.v[i].msg);
	fclose(f);
	fclose(nf);
	export_notes_free(&notes);
	done(c);
	*notes_out = nbuf;
	return buf;
}

static void
test_export(void)
{
	char *out, *notes;

	out = written(
	    "host a { hardware ethernet 02:00:00:00:00:01; fixed-address "
	    "10.0.0.5; next-server 10.0.0.1; filename \"bios/x\"; }\n"
	    "host b { hardware ethernet 02:00:00:00:00:02; }\n"
	    "host c { hardware ethernet 02:00:00:00:00:03; fixed-address "
	    "pc.example, 10.0.0.7; filename \"f\"; }\n"
	    "host d { filename \"f\"; }\n"
	    "host e { hardware ethernet 02:00:00:00:00:05; filename \"\"; }\n"
	    "group { filename \"g\"; next-server boot.example; host f { "
	    "hardware ethernet 02:00:00:00:00:06; } }\n", 0, &notes);
	CHECK_STR(out,
	    "a\t02:00:00:00:00:01\t10.0.0.5\tbios/x\t10.0.0.1\n"
	    "c\t02:00:00:00:00:03\t10.0.0.7\tf\t-\n"
	    "f\t02:00:00:00:00:06\t-\tg\tboot.example\n");
	CHECK_STR(notes,
	    "4: host d not exported: it netboots, but has no Ethernet "
	    "address\n"
	    "5: host e not exported: its boot file is empty\n");
	free(out);
	free(notes);
}

static void
test_hosts_boot(void)
{
	const char *text =
	    "host zz { hardware ethernet 02:00:00:00:00:01; fixed-address "
	    "10.0.0.5; next-server 10.0.0.1; "
	    "filename \"bios/auto_install\"; }\n"
	    "host a { fixed-address 10.0.0.6; filename \"x y\"; }\n";
	char *out, *notes;

	/* Sorted by name: a, then zz; both netboot. */
	out = written(text, 1, &notes);
	CHECK_STR(out,
	    "Hostname  IP address  MAC address        Boot file          "
	    "Boot server\n"
	    "a         10.0.0.6    -                  x\\040y             "
	    "-\n"
	    "zz        10.0.0.5    02:00:00:00:00:01  bios/auto_install  "
	    "10.0.0.1\n");
	free(out);
	free(notes);
	out = written(text, 2, &notes);
	CHECK_STR(out, "hostname,ip,mac,filename,next_server\n"
	    "a,10.0.0.6,,x\\040y,\n"
	    "zz,10.0.0.5,02:00:00:00:00:01,bios/auto_install,10.0.0.1\n");
	free(out);
	free(notes);
}

int
main(void)
{
	test_read_own();
	test_spans();
	test_read_scope();
	test_read_bad();
	test_answers();
	test_default_server();
	test_apply_lines();
	test_apply_layouts();
	test_verify();
	test_check_scope();
	test_check_tftp();
	test_export();
	test_hosts_boot();
	printf("test_netboot: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
