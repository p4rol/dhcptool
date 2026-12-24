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
 * Unit tests for the dhcpd.conf reader and the hosts reports.
 *
 * Tests marked "confparser:" are regression tests for bugs in the program
 * dhcptool hosts replaces; see CHANGELOG.md.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "hosts.h"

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
		fprintf(stderr, "%s:%d: got\n%s\nwanted\n%s\n",		\
		    __FILE__, __LINE__, a_, b_);			\
	}								\
} while (0)

#define IP(a, b, c, d)	((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | \
			    (uint32_t)(c) << 8 | (uint32_t)(d))

static struct conf_list *
parse_n(const char *text, size_t len)
{
	struct conf_list *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, len, c) == -1) {
		perror("parse");
		exit(1);
	}
	return c;
}

static struct conf_list *
parse(const char *text)
{
	return parse_n(text, strlen(text));
}

static void
done(struct conf_list *c)
{
	conf_list_free(c);
	free(c);
}

static int
has_problem(const struct conf_list *c, size_t line, const char *part)
{
	size_t i;

	for (i = 0; i < c->nproblems; i++)
		if (c->problems[i].line == line &&
		    strstr(c->problems[i].msg, part) != NULL)
			return 1;
	return 0;
}

static void
dump_problems(const struct conf_list *c)
{
	size_t i;

	for (i = 0; i < c->nproblems; i++)
		fprintf(stderr, "  problem at %zu: %s\n", c->problems[i].line,
		    c->problems[i].msg);
}

static const struct conf_host *
find(const struct conf_list *c, const char *name)
{
	size_t i;

	for (i = 0; i < c->n; i++)
		if (strcmp(c->v[i].name, name) == 0)
			return &c->v[i];
	return NULL;
}

static char *
capture(const struct conf_list *c, int order, int csv)
{
	const struct conf_host **v;
	char *buf = NULL;
	size_t n, len = 0;
	FILE *f;

	if ((f = open_memstream(&buf, &len)) == NULL ||
	    hosts_sort(c, order, &v, &n) == -1) {
		perror("capture");
		exit(1);
	}
	if ((csv ? hosts_csv(f, v, n) : hosts_table(f, v, n)) == -1) {
		perror("capture");
		exit(1);
	}
	free(v);
	fclose(f);
	return buf;
}

/* The names in the given order, joined by spaces. */
static char *
order_of(const struct conf_list *c, int order)
{
	const struct conf_host **v;
	static char buf[1024];
	size_t i, n, w = 0;

	if (hosts_sort(c, order, &v, &n) == -1) {
		perror("order_of");
		exit(1);
	}
	buf[0] = '\0';
	for (i = 0; i < n; i++)
		w += (size_t)snprintf(buf + w, sizeof(buf) - w, "%s%s",
		    i ? " " : "", v[i]->name);
	free(v);
	return buf;
}

static void
test_typical_file(void)
{
	struct conf_list *c = parse(
	    "# dhcpd.conf\n"
	    "option domain-name \"home.arpa\";\n"
	    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
	    "\toption routers 192.168.10.1;\n"
	    "\trange 192.168.10.100 192.168.10.200;\n"
	    "\n"
	    "\thost mini-1 {\n"
	    "\t\thardware ethernet 00:00:5e:00:53:01;\n"
	    "\t\tfixed-address 192.168.10.4;\n"
	    "\t}\n"
	    "\tgroup {\n"
	    "\t\toption domain-name-servers 192.168.10.9;\n"
	    "\t\thost pixel-01 {\n"
	    "\t\t\thardware ethernet 00:00:5E:00:53:94;\n"
	    "\t\t\tfixed-address 192.168.10.9;\n"
	    "\t\t\toption host-name \"pixel-01\";\n"
	    "\t\t}\n"
	    "\t}\n"
	    "}\n");
	const struct conf_host *h;

	CHECK(c->n == 2 && c->problems_total == 0);
	dump_problems(c);
	h = find(c, "mini-1");
	CHECK(h != NULL);
	if (h != NULL) {
		CHECK(h->line == 7);
		CHECK(strcmp(h->hw_type, "ethernet") == 0 && h->hw_len == 6);
		CHECK(h->hw[0] == 0x00 && h->hw[5] == 0x01);
		CHECK(h->naddr == 1 && h->addr[0].ip == IP(192, 168, 10, 4));
	}
	h = find(c, "pixel-01");
	CHECK(h != NULL && h->line == 13 && h->hw[5] == 0x94);
	done(c);
}

/* confparser: a one-line host block took the next host's data. */
static void
test_one_line_host(void)
{
	struct conf_list *c = parse(
	    "host one { hardware ethernet 00:00:00:00:00:01; "
	    "fixed-address 10.0.0.1; }\n"
	    "host two {\n"
	    "  hardware ethernet 00:00:00:00:00:02;\n"
	    "  fixed-address 10.0.0.2;\n"
	    "}\n");
	const struct conf_host *one, *two;

	CHECK(c->n == 2 && c->problems_total == 0);
	one = find(c, "one");
	two = find(c, "two");
	CHECK(one != NULL && one->naddr == 1 &&
	    one->addr[0].ip == IP(10, 0, 0, 1) && one->hw[5] == 0x01);
	CHECK(two != NULL && two->naddr == 1 &&
	    two->addr[0].ip == IP(10, 0, 0, 2) && two->hw[5] == 0x02);
	done(c);
}

/* confparser: a statement on the line of the closing "}" was lost. */
static void
test_statement_before_brace(void)
{
	struct conf_list *c = parse(
	    "host three {\n"
	    "  hardware ethernet 00:00:00:00:00:03;\n"
	    "  fixed-address 10.0.0.3; }\n");

	CHECK(c->n == 1 && c->problems_total == 0);
	CHECK(c->n == 1 && c->v[0].naddr == 1 &&
	    c->v[0].addr[0].ip == IP(10, 0, 0, 3));
	done(c);
}

/* confparser: a "}" in a comment or a string ended the host block. */
static void
test_braces_in_comments_and_strings(void)
{
	struct conf_list *c = parse(
	    "host a {\n"
	    "  fixed-address 10.0.0.1; # was { 10.0.0.9 }\n"
	    "  option host-name \"x}y\";\n"
	    "  hardware ethernet 00:00:00:00:00:0a;\n"
	    "}\n"
	    "host b { fixed-address 10.0.0.2; }\n");
	const struct conf_host *a = find(c, "a");

	CHECK(c->n == 2 && c->problems_total == 0);
	dump_problems(c);
	CHECK(a != NULL && a->hw_len == 6 && a->hw[5] == 0x0a);
	CHECK(find(c, "b") != NULL);
	done(c);
}

/* confparser: a host block without "}" at the end was dropped silently. */
static void
test_unclosed_host(void)
{
	struct conf_list *c = parse(
	    "host ok { fixed-address 10.0.0.1; }\n"
	    "host lost {\n"
	    "  fixed-address 10.0.0.6;\n");

	CHECK(c->n == 1 && c->problems_total == 1);
	CHECK(has_problem(c, 2, "host lost skipped: no \"}\" before the end"));
	done(c);
}

/* confparser: a statement longer than 255 bytes overflowed a stack buffer. */
static void
test_long_statement(void)
{
	char text[9000];
	size_t w;

	w = (size_t)snprintf(text, sizeof(text), "host big {\n  option x-");
	memset(text + w, 'a', 8000);
	w += 8000;
	snprintf(text + w, sizeof(text) - w,
	    " 1;\n  fixed-address 10.0.0.7;\n}\n");
	{
		struct conf_list *c = parse(text);

		CHECK(c->n == 1 && c->problems_total == 0);
		CHECK(c->n == 1 && c->v[0].naddr == 1);
		done(c);
	}
}

/* confparser: several fixed addresses left the address empty. */
static void
test_several_addresses(void)
{
	struct conf_list *c = parse(
	    "host multi {\n"
	    "  fixed-address 10.0.0.9, 10.0.1.9,printer.home.arpa;\n"
	    "}\n");

	CHECK(c->n == 1 && c->problems_total == 0);
	if (c->n == 1) {
		CHECK(c->v[0].naddr == 3);
		CHECK(c->v[0].addr[0].ip == IP(10, 0, 0, 9));
		CHECK(c->v[0].addr[1].ip == IP(10, 0, 1, 9));
		CHECK_STR(c->v[0].addr[2].name, "printer.home.arpa");
	}
	done(c);
}

/*
 * confparser: -i compared addresses in network byte order, so on
 * little-endian machines 10.0.2.1 came before 10.0.1.5.
 */
static void
test_address_order(void)
{
	struct conf_list *c = parse(
	    "host b { fixed-address 10.0.2.1; }\n"
	    "host a { fixed-address 10.0.1.5; }\n"
	    "host d { fixed-address 10.0.0.10; }\n"
	    "host c { fixed-address 10.0.0.2; }\n"
	    "host e { fixed-address 9.255.255.255; }\n");

	CHECK_STR(order_of(c, HOSTS_BY_IP), "e c d a b");
	done(c);
}

/*
 * confparser: with -i, a host without a fixed-address made it exit with
 * "Invalid IP address".  Such hosts now come last, by name.
 */
static void
test_address_order_without_address(void)
{
	struct conf_list *c = parse(
	    "host dyn2 { hardware ethernet 00:00:00:00:00:04; }\n"
	    "host fixed { fixed-address 10.0.0.5; }\n"
	    "host named { fixed-address printer.home.arpa; }\n"
	    "host both { fixed-address printer.home.arpa, 10.0.0.1; }\n"
	    "host dyn1 { hardware ethernet 00:00:00:00:00:05; }\n");

	CHECK_STR(order_of(c, HOSTS_BY_IP), "both fixed dyn1 dyn2 named");
	done(c);
}

/* confparser: names were sorted by byte value, so "Zulu" came first. */
static void
test_name_order(void)
{
	struct conf_list *c = parse(
	    "host alpha { }\n"
	    "host Zulu { }\n"
	    "host beta { }\n"
	    "host Alpha { }\n"
	    "host alpha { }\n");

	CHECK_STR(order_of(c, HOSTS_BY_NAME), "Alpha alpha alpha beta Zulu");
	{
		const struct conf_host **v;
		size_t n;

		/* Equal names keep file order. */
		CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0 && n == 5);
		if (n == 5)
			CHECK(v[1]->line == 1 && v[2]->line == 5);
		free(v);
	}
	done(c);
}

/* confparser: names longer than 60 bytes broke the table's alignment. */
static void
test_table_alignment(void)
{
	char text[256], name[71], *out, *line;
	struct conf_list *c;
	int rows = 0;

	memset(name, 'h', 70);
	name[70] = '\0';
	snprintf(text, sizeof(text), "host %s { fixed-address 10.0.0.8; }\n"
	    "host b { hardware ethernet 0:1:2:3:4:5; }\n", name);
	c = parse(text);
	out = capture(c, HOSTS_BY_NAME, 0);
	/*
	 * Every row starts its second column at 72 (70 + 2) and its third
	 * at 84 (72 + 10, the width of "IP address", + 2).
	 */
	for (line = out; *line; line = strchr(line, '\n') + 1) {
		CHECK(strchr(line, '\n') - line > 84);
		CHECK(line[70] == ' ' && line[71] == ' ' && line[72] != ' ');
		CHECK(line[82] == ' ' && line[83] == ' ' && line[84] != ' ');
		rows++;
	}
	CHECK(rows == 3);
	free(out);
	done(c);
}

static void
test_output(void)
{
	struct conf_list *c = parse(
	    "host printer { hardware ethernet 00:1A:2B:3C:4D:5E; "
	    "fixed-address 10.0.0.20, 10.0.0.21; }\n"
	    "host laptop { hardware ethernet laptop; }\n"
	    "host nas { fixed-address nas.home.arpa; }\n");
	char *out;

	CHECK(c->problems_total == 0);
	out = capture(c, HOSTS_BY_NAME, 0);
	CHECK_STR(out,
	    "Hostname  IP address           MAC address\n"
	    "laptop    -                    laptop\n"
	    "nas       nas.home.arpa        -\n"
	    "printer   10.0.0.20,10.0.0.21  00:1a:2b:3c:4d:5e\n");
	free(out);
	out = capture(c, HOSTS_BY_IP, 1);
	CHECK_STR(out,
	    "hostname,ip,mac\n"
	    "printer,\"10.0.0.20,10.0.0.21\",00:1a:2b:3c:4d:5e\n"
	    "laptop,,laptop\n"
	    "nas,nas.home.arpa,\n");
	free(out);
	done(c);

	c = parse("# no hosts\n");
	out = capture(c, HOSTS_BY_NAME, 0);
	CHECK_STR(out, "Hostname  IP address  MAC address\n");
	free(out);
	out = capture(c, HOSTS_BY_NAME, 1);
	CHECK_STR(out, "hostname,ip,mac\n");
	free(out);
	done(c);
}

/* What dhcpd's lexer and parser accept, beyond the plain layout. */
static void
test_dhcpd_syntax(void)
{
	struct conf_list *c = parse(
	    "HOST upper {\r\n"
	    "\tHardware Ethernet 0:a:b:c:d:e;\r\n"
	    "\tFixed-Address 10.0.0.1;\r\n"
	    "}\r\n"
	    "host\nsplit\n{\nfixed-address\n10.0.0.2\n,\n10.0.0.3\n;\n}\n"
	    "host tunnel { hardware ipsec-tunnel 01:02:03; }\n"
	    "host quoted { option x \"a\\\"; fixed-address 10.0.0.4; }\n"
	    "host a.b_c-d { }\n"
	    "host#comment\n x { fixed-address 10.0.0.5; }\n");
	const struct conf_host *h;

	CHECK(c->n == 6 && c->problems_total == 0);
	dump_problems(c);
	h = find(c, "upper");
	CHECK(h != NULL && strcmp(h->hw_type, "ethernet") == 0 &&
	    h->hw[1] == 0x0a && h->naddr == 1);
	h = find(c, "split");
	CHECK(h != NULL && h->naddr == 2 && h->addr[1].ip == IP(10, 0, 0, 3));
	h = find(c, "tunnel");
	CHECK(h != NULL && strcmp(h->hw_type, "ipsec-tunnel") == 0 &&
	    h->hw_len == 3);
	/* dhcpd ends a string at '"' even after a backslash. */
	h = find(c, "quoted");
	CHECK(h != NULL && h->naddr == 1 && h->addr[0].ip == IP(10, 0, 0, 4));
	CHECK(find(c, "a.b_c-d") != NULL);
	h = find(c, "x");
	CHECK(h != NULL && h->line == 17);
	done(c);
}

static void
test_bad_hosts(void)
{
	static const struct {
		const char	*text;
		size_t		 line;
		const char	*problem;
	} cases[] = {
		{ "host { }\n", 1, "bad host declaration \"host {\"" },
		{ "host a b { }\n", 1, "bad host declaration \"host a b {\"" },
		{ "host \"q\" { }\n", 1, "bad host declaration" },
		{ "host a..b { }\n", 1, "bad host declaration" },
		{ "host a. { }\n", 1, "bad host declaration" },
		{ "host a/b { }\n", 1, "bad host declaration" },
		{ "host a {\n hardware ethernet zz:zz;\n}\n", 2,
		    "host a skipped: bad hardware \"ethernet zz:zz\"" },
		{ "host a { hardware token-ring 00:01; }\n", 1,
		    "bad hardware \"token-ring 00:01\"" },
		{ "host a { hardware ethernet; }\n", 1, "bad hardware" },
		{ "host a { hardware ethernet 0:1 2:3; }\n", 1,
		    "bad hardware" },
		{ "host a { hardware ethernet "
		    "0:1:2:3:4:5:6:7:8:9:a:b:c:d:e:f:10; }\n", 1,
		    "bad hardware" },
		{ "host a { hardware ipsec-tunnel name; }\n", 1,
		    "bad hardware" },
		{ "host a { hardware ethernet 10.0.0.1; }\n", 1,
		    "bad hardware" },
		{ "host a { fixed-address 10.0.0.300; }\n", 1,
		    "host a skipped: bad fixed-address \"10.0.0.300\"" },
		{ "host a { fixed-address; }\n", 1, "bad fixed-address" },
		{ "host a { fixed-address 10.0.0.1,; }\n", 1,
		    "bad fixed-address" },
		{ "host a { fixed-address 10.0.0.1 10.0.0.2; }\n", 1,
		    "bad fixed-address" },
		{ "host a { fixed-address \"10.0.0.1\"; }\n", 1,
		    "bad fixed-address" },
		{ "host a {\n fixed-address 10.0.0.1\n}\n", 2,
		    "host a skipped: no \";\" after "
		    "\"fixed-address 10.0.0.1\"" },
		{ "host a {\n group { }\n}\n", 2,
		    "host a skipped: a block inside it, \"group {\"" },
		{ "host a {\n host b { }\n}\n", 2, "a block inside it" },
	};
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct conf_list *c = parse(cases[i].text);

		CHECK(c->n == 0 && c->problems_total == 1);
		if (!has_problem(c, cases[i].line, cases[i].problem)) {
			CHECK(!"problem not found");
			fprintf(stderr, "  case %zu: %s", i, cases[i].text);
			dump_problems(c);
		}
		done(c);
	}
}

static void
test_bad_hosts_do_not_stop_parsing(void)
{
	struct conf_list *c = parse(
	    "host bad1 { fixed-address 1.2.3.400; }\n"
	    "host good1 { fixed-address 10.0.0.1; }\n"
	    "host bad2 { group { host inner { fixed-address 10.0.0.9; } } }\n"
	    "host good2 { fixed-address 10.0.0.2; }\n");

	CHECK(c->n == 2 && c->problems_total == 2);
	CHECK(find(c, "good1") != NULL && find(c, "good2") != NULL);
	CHECK(find(c, "inner") == NULL);
	done(c);
}

static void
test_structure_problems(void)
{
	struct conf_list *c;

	c = parse("option a 1;\n}\nhost x { }\n");
	CHECK(c->n == 1 && has_problem(c, 2, "\"}\" without a \"{\""));
	done(c);

	c = parse("subnet 10.0.0.0 netmask 255.0.0.0 {\n"
	    "  host x { }\n");
	CHECK(c->n == 1 && c->problems_total == 1 &&
	    has_problem(c, 1, "no \"}\" for this \"{\""));
	done(c);

	c = parse("option a 1\n}\n");
	CHECK(has_problem(c, 1, "no \";\" after \"option a 1\""));
	done(c);

	c = parse("option domain-name \"x;\nhost a { }\n");
	CHECK(c->n == 0 && c->problems_total == 1 &&
	    has_problem(c, 1, "no closing '\"'"));
	done(c);

	c = parse("option a 1;\noption b");
	CHECK(c->problems_total == 1 &&
	    has_problem(c, 2, "no \";\" after \"option b\" before the end"));
	done(c);

	c = parse("host x;\n");
	CHECK(c->n == 0 && has_problem(c, 1, "\"host x\" has no block"));
	done(c);
}

static void
test_last_one_counts(void)
{
	struct conf_list *c = parse(
	    "host a {\n"
	    "  hardware ethernet 00:00:00:00:00:01;\n"
	    "  fixed-address 10.0.0.1;\n"
	    "  hardware ethernet 00:00:00:00:00:02;\n"
	    "  fixed-address 10.0.0.2, 10.0.0.3;\n"
	    "}\n");

	CHECK(c->n == 1 && c->problems_total == 2);
	CHECK(has_problem(c, 4, "host a: hardware given twice"));
	CHECK(has_problem(c, 5, "host a: fixed-address given twice"));
	if (c->n == 1) {
		CHECK(c->v[0].hw[5] == 0x02);
		CHECK(c->v[0].naddr == 2 &&
		    c->v[0].addr[0].ip == IP(10, 0, 0, 2));
	}
	done(c);
}

static void
test_limits(void)
{
	char text[4096], *p;
	size_t i, w;
	struct conf_list *c;

	/* A name of 253 bytes is read; 254 is not. */
	for (i = 253; i <= 254; i++) {
		w = (size_t)snprintf(text, sizeof(text), "host ");
		memset(text + w, 'n', i);
		snprintf(text + w + i, sizeof(text) - w - i, " { }\n");
		c = parse(text);
		if (i == 253)
			CHECK(c->n == 1 && strlen(c->v[0].name) == 253);
		else
			CHECK(c->n == 0 && has_problem(c, 1,
			    "host name longer than 253 bytes"));
		done(c);
	}

	/* 64 addresses are read; 65 are not. */
	for (i = 64; i <= 65; i++) {
		size_t k;

		w = (size_t)snprintf(text, sizeof(text),
		    "host a { fixed-address ");
		for (k = 0; k < i; k++)
			w += (size_t)snprintf(text + w, sizeof(text) - w,
			    "%s10.0.0.%zu", k ? ", " : "", k);
		snprintf(text + w, sizeof(text) - w, "; }\n");
		c = parse(text);
		if (i == 64)
			CHECK(c->n == 1 && c->v[0].naddr == 64 &&
			    c->v[0].addr[63].ip == IP(10, 0, 0, 63));
		else
			CHECK(c->n == 0 && has_problem(c, 1,
			    "more than 64 addresses"));
		done(c);
	}

	/* Blocks nested 64 deep are read; 65 deep stops the reader. */
	for (i = 64; i <= 65; i++) {
		p = text;
		for (w = 0; w + 1 < i; w++)
			p += sprintf(p, "group {\n");
		p += sprintf(p, "host deep { }\n");
		for (w = 0; w + 1 < i; w++)
			p += sprintf(p, "}\n");
		c = parse(text);
		if (i == 64)
			CHECK(c->n == 1 && c->problems_total == 0);
		else
			CHECK(c->n == 0 && c->problems_total == 1 &&
			    has_problem(c, 65, "nested more than 64 deep"));
		done(c);
	}
}

static void
test_problem_cap(void)
{
	char text[8000];
	size_t i, w = 0;
	struct conf_list *c;

	for (i = 0; i < 150; i++)
		w += (size_t)snprintf(text + w, sizeof(text) - w,
		    "host h%zu { fixed-address x..y; }\n", i);
	c = parse(text);
	CHECK(c->n == 0 && c->nproblems == LEASE_PROBLEMS_MAX &&
	    c->problems_total == 150);
	done(c);
}

static void
test_nul_bytes(void)
{
	static const char text[] = "host a\0b { }\nhost c { fixed-address "
	    "10.0.0.1\0; }\nhost d { hardware ethernet 0:1\0; }\nhost e { }\n";
	struct conf_list *c = parse_n(text, sizeof(text) - 1);

	CHECK(c->n == 1 && find(c, "e") != NULL && c->problems_total == 3);
	done(c);
}

static void
test_round_trip(void)
{
	struct conf_list *c = parse(
	    "host a { hardware ethernet 0:1:2:3:4:5; fixed-address 10.0.0.1, "
	    "b.home.arpa; }\n"
	    "host b { hardware ethernet b-ethers; }\n"
	    "host c { hardware ipsec-tunnel 1:2:3:4:5:6:7:8:9:a:b:c:d:e:f:10; "
	    "}\n"
	    "host d { }\n"), *r;
	char *buf = NULL;
	size_t i, len = 0;
	FILE *f = open_memstream(&buf, &len);

	CHECK(c->n == 4 && c->problems_total == 0);
	for (i = 0; i < c->n; i++)
		CHECK(conf_write_host(f, &c->v[i]) == 0);
	fclose(f);
	CHECK_STR(buf,
	    "host a {\n\thardware ethernet 00:01:02:03:04:05;\n"
	    "\tfixed-address 10.0.0.1, b.home.arpa;\n}\n"
	    "host b {\n\thardware ethernet b-ethers;\n}\n"
	    "host c {\n\thardware ipsec-tunnel "
	    "01:02:03:04:05:06:07:08:09:0a:0b:0c:0d:0e:0f:10;\n}\n"
	    "host d {\n}\n");
	r = parse(buf);
	CHECK(r->n == c->n && r->problems_total == 0);
	for (i = 0; i < c->n && i < r->n; i++)
		CHECK(conf_host_equal(&c->v[i], &r->v[i]));
	free(buf);
	done(r);
	done(c);
}

static const struct conf_host *
host_named(const struct conf_list *c, const char *name)
{
	size_t i;

	for (i = 0; i < c->n; i++)
		if (strcmp(c->v[i].name, name) == 0)
			return &c->v[i];
	return NULL;
}

/* The host exists, with this host-name from there (bad: no usable name). */
static int
named(const struct conf_list *c, const char *host, int from,
    const char *host_name)
{
	const struct conf_host *h = host_named(c, host);

	if (h == NULL) {
		fprintf(stderr, "no host %s\n", host);
		return 0;
	}
	if (h->host_name_from != from || strcmp(h->host_name, host_name) != 0) {
		fprintf(stderr, "host %s: from %d \"%s\", wanted %d \"%s\"\n",
		    host, h->host_name_from, h->host_name, from, host_name);
		return 0;
	}
	return 1;
}

static void
test_host_name_sources(void)
{
	/* Settings reach the blocks that open after them, as clone_group(). */
	struct conf_list *c = parse(
	    "host none { fixed-address 10.0.0.1; }\n"			/* 1 */
	    "host own { option host-name \"alpha\"; }\n"
	    "group {\n"
	    "  host early { }\n"
	    "  option host-name \"g\";\n"				/* 5 */
	    "  host inherits { }\n"
	    "  host overrides { option host-name \"mine\"; }\n"
	    "  group { option host-name \"inner\"; host nested { } }\n"
	    "  host after-inner { }\n"
	    "}\n"							/* 10 */
	    "group {\n"
	    "  host before-decl { }\n"
	    "  use-host-decl-names on;\n"
	    "  host decl { }\n"
	    "  host decl-own { option host-name \"other\"; }\n"	/* 15 */
	    "  group { use-host-decl-names off; host decl-off { } }\n"
	    "  group { option host-name \"wins\"; host decl-scope { } }\n"
	    "}\n"
	    "host outside { }\n");

	CHECK(c->problems_total == 0 && c->n == 13);
	CHECK(named(c, "none", CONF_HN_NONE, ""));
	CHECK(named(c, "own", CONF_HN_OPTION, "alpha"));
	CHECK(named(c, "early", CONF_HN_NONE, ""));
	CHECK(named(c, "inherits", CONF_HN_SCOPE, "g"));
	CHECK(named(c, "overrides", CONF_HN_OPTION, "mine"));
	CHECK(named(c, "nested", CONF_HN_SCOPE, "inner"));
	CHECK(named(c, "after-inner", CONF_HN_SCOPE, "g"));
	CHECK(named(c, "before-decl", CONF_HN_NONE, ""));
	CHECK(named(c, "decl", CONF_HN_DECL, "decl"));
	CHECK(named(c, "decl-own", CONF_HN_OPTION, "other"));
	CHECK(named(c, "decl-off", CONF_HN_NONE, ""));
	/* dhcpd only uses the block's name when no host-name is set at all. */
	CHECK(named(c, "decl-scope", CONF_HN_SCOPE, "wins"));
	CHECK(named(c, "outside", CONF_HN_NONE, ""));
	done(c);

	/* The top level reaches subnets and shared networks; keyword case. */
	c = parse(
	    "USE-HOST-DECL-NAMES True;\n"
	    "subnet 10.0.0.0 netmask 255.0.0.0 { host a { } }\n"
	    "shared-network n {\n"
	    "  use-host-decl-names \"off\";\n"
	    "  subnet 10.1.0.0 netmask 255.255.0.0 { host b { } }\n"
	    "}\n"
	    "host c { Option Host-Name \"x\"; option host-name \"last\"; }\n");
	CHECK(c->problems_total == 0);
	CHECK(named(c, "a", CONF_HN_DECL, "a"));
	CHECK(named(c, "b", CONF_HN_NONE, ""));
	CHECK(named(c, "c", CONF_HN_OPTION, "last"));
	done(c);
}

static void
test_host_name_values(void)
{
	char text[1024];
	size_t w;
	struct conf_list *c = parse(
	    "host esc { option host-name \"a\\b\\\\c\"; }\n"		/* 1 */
	    "host hex { option host-name 70:69; }\n"
	    "host empty { option host-name \"\"; }\n"
	    "host blank { option host-name \"a b\"; }\n"
	    "host hash { option host-name \"a#b\"; }\n"			/* 5 */
	    "host ctl { option host-name \"a\tb\"; }\n"
	    "host high { option host-name \"caf\xc3\xa9\"; }\n"
	    "host dots { option host-name \"pi.home.arpa\"; }\n");
	const struct conf_host *h;

	CHECK(c->problems_total == 0 && c->n == 8);
	/* read_string(): a backslash is dropped, the byte after it kept. */
	CHECK(named(c, "esc", CONF_HN_OPTION, "ab\\c"));
	CHECK(named(c, "dots", CONF_HN_OPTION, "pi.home.arpa"));
	if ((h = host_named(c, "hex")) != NULL)
		CHECK(h->host_name_from == CONF_HN_OPTION &&
		    h->host_name[0] == '\0' && h->host_name_bad != NULL &&
		    strcmp(h->host_name_bad, "is given as hex bytes") == 0);
	if ((h = host_named(c, "empty")) != NULL)
		CHECK(h->host_name_bad != NULL &&
		    strcmp(h->host_name_bad, "is empty") == 0);
	if ((h = host_named(c, "blank")) != NULL)
		CHECK(h->host_name[0] == '\0' && h->host_name_bad != NULL &&
		    strstr(h->host_name_bad, "blanks") != NULL);
	if ((h = host_named(c, "hash")) != NULL)
		CHECK(h->host_name[0] == '\0' && h->host_name_bad != NULL);
	if ((h = host_named(c, "ctl")) != NULL)
		CHECK(h->host_name[0] == '\0' && h->host_name_bad != NULL);
	if ((h = host_named(c, "high")) != NULL)
		CHECK(h->host_name[0] == '\0' && h->host_name_bad != NULL);
	/* A usable name has no reason against it. */
	if ((h = host_named(c, "dots")) != NULL)
		CHECK(h->host_name_bad == NULL);
	done(c);

	/* 253 bytes are kept; 254 are too long. */
	for (w = 253; w <= 254; w++) {
		size_t n = (size_t)snprintf(text, sizeof(text),
		    "host a { option host-name \"");

		memset(text + n, 'n', w);
		snprintf(text + n + w, sizeof(text) - n - w, "\"; }\n");
		c = parse(text);
		CHECK(c->problems_total == 0 && c->n == 1);
		if (c->n == 1 && w == 253)
			CHECK(strlen(c->v[0].host_name) == 253 &&
			    c->v[0].host_name_bad == NULL);
		else if (c->n == 1)
			CHECK(c->v[0].host_name[0] == '\0' &&
			    c->v[0].host_name_bad != NULL &&
			    strstr(c->v[0].host_name_bad, "longer") != NULL);
		done(c);
	}
}

static void
test_host_name_problems(void)
{
	/* What dhcpd refuses, so that it does not start, is a problem. */
	struct conf_list *c = parse(
	    "host unquoted { option host-name pixel; }\n"		/* 1 */
	    "host two { option host-name \"a\", \"b\"; }\n"
	    "host long-hex { option host-name 706:9; }\n"
	    "host inside { use-host-decl-names on; }\n"
	    "use-host-decl-names maybe;\n"				/* 5 */
	    "use-host-decl-names;\n"
	    "option host-name;\n"
	    "host kept { option host-name \"k\"; option host-name bad; }\n");

	CHECK(c->problems_total == 8);
	CHECK(has_problem(c, 1, "quoted name or hex bytes"));
	CHECK(has_problem(c, 2, "quoted name or hex bytes"));
	CHECK(has_problem(c, 3, "quoted name or hex bytes"));
	CHECK(has_problem(c, 4, "host inside: use-host-decl-names is not "
	    "allowed in a host block"));
	CHECK(has_problem(c, 5, "on, off, true or false"));
	CHECK(has_problem(c, 6, "on, off, true or false"));
	CHECK(has_problem(c, 7, "quoted name or hex bytes"));
	CHECK(has_problem(c, 8, "quoted name or hex bytes"));
	/* The hosts themselves are still read; a refused value changes none. */
	CHECK(c->n == 5);
	CHECK(named(c, "unquoted", CONF_HN_NONE, ""));
	CHECK(named(c, "kept", CONF_HN_OPTION, "k"));
	done(c);
}

int
main(void)
{
	test_typical_file();
	test_one_line_host();
	test_statement_before_brace();
	test_braces_in_comments_and_strings();
	test_unclosed_host();
	test_long_statement();
	test_several_addresses();
	test_address_order();
	test_address_order_without_address();
	test_name_order();
	test_table_alignment();
	test_output();
	test_dhcpd_syntax();
	test_bad_hosts();
	test_bad_hosts_do_not_stop_parsing();
	test_structure_problems();
	test_last_one_counts();
	test_limits();
	test_problem_cap();
	test_nul_bytes();
	test_round_trip();
	test_host_name_sources();
	test_host_name_values();
	test_host_name_problems();
	printf("test_conf: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
