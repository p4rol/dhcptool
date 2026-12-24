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
 * Unit tests for dhcptool subnets: subnet sizes, ranges, fixed addresses,
 * lease counts, shared-network totals and the table and CSV.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "lease.h"
#include "subnets.h"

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

/* 2026-01-01 00:00:00 UTC; leases end in 2000 (expired) or 2099 (active). */
#define NOW	1767225600LL

#define LEASE_AS(ip, ends, mac, extra)					\
	"lease " ip " {\n"						\
	"\tstarts 4 2025/12/01 00:00:00 UTC;\n"				\
	"\tends 4 " ends " 00:00:00 UTC;\n"				\
	"\thardware ethernet " mac ";\n"				\
	extra								\
	"}\n"
#define LEASE(ip, ends)	LEASE_AS(ip, ends, "00:00:00:00:00:09", "")
#define ACTIVE	"2099/01/01"
#define EXPIRED	"2000/01/01"

struct result {
	struct conf_list	*c;
	struct lease_list	*l;
	struct subnet_stat	*st;
	size_t			 n;
};

static struct result
stats(const char *conf_text, const char *leases_text)
{
	struct result r;

	memset(&r, 0, sizeof(r));
	if ((r.c = calloc(1, sizeof(*r.c))) == NULL ||
	    conf_parse(conf_text, strlen(conf_text), r.c) == -1)
		exit(1);
	if (r.c->problems_total != 0) {
		fprintf(stderr, "conf problem at %zu: %s\n",
		    r.c->problems[0].line, r.c->problems[0].msg);
		failures++;
	}
	if (leases_text != NULL) {
		if ((r.l = calloc(1, sizeof(*r.l))) == NULL ||
		    lease_parse(leases_text, strlen(leases_text), r.l) == -1)
			exit(1);
		if (r.l->problems_total != 0) {
			fprintf(stderr, "lease problem: %s\n",
			    r.l->problems[0].msg);
			failures++;
		}
	}
	if (subnets_stats(r.c, r.l, NOW, &r.st, &r.n) == -1) {
		perror("subnets_stats");
		exit(1);
	}
	return r;
}

static void
done(struct result *r)
{
	free(r->st);
	conf_list_free(r->c);
	free(r->c);
	if (r->l != NULL) {
		lease_list_free(r->l);
		free(r->l);
	}
}

static char *
table(const struct result *r, int csv)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *f = open_memstream(&buf, &len);

	if (f == NULL)
		exit(1);
	if (csv)
		subnets_csv(f, r->st, r->n, r->l != NULL);
	else if (subnets_table(f, r->st, r->n, r->l != NULL) == -1)
		exit(1);
	fclose(f);
	return buf;
}

/* Size of the one subnet in "subnet NET netmask MASK { }". */
static uint64_t
size_of(const char *net, const char *mask, int *prefix)
{
	char text[128];
	struct result r;
	uint64_t size;

	snprintf(text, sizeof(text), "subnet %s netmask %s { }\n", net, mask);
	r = stats(text, NULL);
	size = r.n == 1 ? r.st[0].size : 0;
	*prefix = r.n == 1 ? r.st[0].prefix : -2;
	done(&r);
	return size;
}

static void
test_sizes(void)
{
	int p;

	CHECK(size_of("10.0.0.0", "255.255.255.0", &p) == 254 && p == 24);
	CHECK(size_of("10.0.0.0", "255.255.255.252", &p) == 2 && p == 30);
	CHECK(size_of("10.0.0.0", "255.255.255.254", &p) == 2 && p == 31);
	CHECK(size_of("10.0.0.1", "255.255.255.255", &p) == 1 && p == 32);
	CHECK(size_of("10.0.0.0", "255.0.0.0", &p) == 16777214 && p == 8);
	CHECK(size_of("0.0.0.0", "0.0.0.0", &p) == 4294967294ULL && p == 0);
	/* A mask that is not a prefix: 16 free bits. */
	CHECK(size_of("10.0.0.0", "255.0.255.0", &p) == 65534 && p == -1);
}

static void
test_ranges(void)
{
	struct result r;

	/* The network and broadcast addresses are not in the range. */
	r = stats("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.0 10.0.0.255;\n}\n", NULL);
	CHECK(r.n == 1 && r.st[0].range == 254 && r.st[0].unused == 0);
	done(&r);

	/* Overlapping and touching ranges count each address once. */
	r = stats("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.150;\n"
	    "\trange 10.0.0.140 10.0.0.200;\n"
	    "\trange 10.0.0.201 10.0.0.210;\n"
	    "\trange 10.0.0.150;\n"
	    "\trange 10.0.0.10 10.0.0.1;\n}\n", NULL);
	CHECK(r.n == 1 && r.st[0].range == 111 + 10);
	done(&r);

	/* Only the part inside the subnet counts. */
	r = stats("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.250 10.0.1.5;\n}\n", NULL);
	CHECK(r.n == 1 && r.st[0].range == 5);
	done(&r);

	/*
	 * With a mask that is not a prefix, only members count: 10.0.0.1 to
	 * 10.0.3.1 holds 10.0.x.1 for x = 0-3, and 10.0.0.1 is the network
	 * address (all free bits 0), so 3.
	 */
	r = stats("subnet 10.0.0.1 netmask 255.255.0.255 {\n"
	    "\trange 10.0.0.1 10.0.3.1;\n}\n", NULL);
	CHECK(r.n == 1 && r.st[0].size == 254 && r.st[0].range == 3);
	done(&r);

	/* A whole /31 is usable. */
	r = stats("subnet 10.0.0.0 netmask 255.255.255.254 {\n"
	    "\trange 10.0.0.0 10.0.0.1;\n}\n", NULL);
	CHECK(r.n == 1 && r.st[0].range == 2);
	done(&r);
}

static void
test_fixed_and_unused(void)
{
	struct result r = stats(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.200;\n}\n"
	    "host a { fixed-address 10.0.0.10, 10.0.0.150; }\n"
	    "host b { fixed-address 10.0.0.10; }\n"
	    "host c { fixed-address 10.0.0.0, 10.0.0.255; }\n"
	    "host d { fixed-address 10.9.9.9, d.home.arpa; }\n", NULL);

	/* .10 once, .150 in the range; .0, .255 and 10.9.9.9 do not count. */
	CHECK(r.n == 1 && r.st[0].fixed == 2);
	CHECK(r.n == 1 && r.st[0].unused == 254 - 101 - 1);
	done(&r);
}

static void
test_leases(void)
{
	struct result r = stats(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.109;\n}\n",
	    LEASE("10.0.0.100", ACTIVE)
	    LEASE("10.0.0.101", ACTIVE)
	    LEASE("10.0.0.102", EXPIRED)
	    LEASE_AS("10.0.0.103", EXPIRED, "00:00:00:00:00:09",
	    "\tabandoned;\n")
	    LEASE("10.0.0.50", ACTIVE)
	    LEASE("10.9.9.9", ACTIVE)
	    /* Released: the later record counts. */
	    LEASE("10.0.0.104", ACTIVE)
	    LEASE("10.0.0.104", EXPIRED));

	CHECK(r.n == 1);
	if (r.n == 1) {
		CHECK(r.st[0].range == 10);
		CHECK(r.st[0].leased == 2);
		CHECK(r.st[0].abandoned == 1);
		CHECK(r.st[0].free == 7);
		CHECK(r.st[0].outside == 1);
		CHECK(subnets_used(&r.st[0]) == 30);
	}
	done(&r);

	/* Rounded down: 2 of 3 is 66%, and only a full range is 100%. */
	r = stats("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.1 10.0.0.3;\n}\n",
	    LEASE("10.0.0.1", ACTIVE) LEASE("10.0.0.2", ACTIVE));
	CHECK(r.n == 1 && subnets_used(&r.st[0]) == 66);
	done(&r);
	r = stats("subnet 10.0.0.0 netmask 255.255.255.0 { }\n", NULL);
	CHECK(r.n == 1 && subnets_used(&r.st[0]) == -1);
	done(&r);
}

/* A lease or fixed address belongs to the first subnet that holds it. */
static void
test_first_subnet_wins(void)
{
	struct result r = stats(
	    "subnet 10.0.0.0 netmask 255.255.0.0 { range 10.0.0.1 10.0.0.9; }\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.1 10.0.0.9; "
	    "}\n"
	    "host a { fixed-address 10.0.0.20; }\n",
	    LEASE("10.0.0.5", ACTIVE));

	CHECK(r.n == 2);
	if (r.n == 2) {
		CHECK(r.st[0].prefix == 16 && r.st[0].leased == 1 &&
		    r.st[0].fixed == 1);
		CHECK(r.st[1].prefix == 24 && r.st[1].leased == 0 &&
		    r.st[1].fixed == 0);
	}
	done(&r);
}

static const char shared_conf[] =
    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
    "\trange 192.168.10.100 192.168.10.200;\n"
    "}\n"
    "shared-network \"office lan\" {\n"
    "\tsubnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.1 10.0.0.10; }\n"
    "\tsubnet 10.0.1.0 netmask 255.255.255.0 { range 10.0.1.1 10.0.1.10; }\n"
    "}\n"
    "subnet 172.16.0.0 netmask 255.255.0.0 { }\n"
    "host a { hardware ethernet 0:0:0:0:0:1; fixed-address 192.168.10.10; }\n";

static void
test_shared_networks(void)
{
	struct result r = stats(shared_conf,
	    LEASE("192.168.10.150", ACTIVE)
	    LEASE("10.0.0.1", ACTIVE)
	    LEASE("10.0.1.1", ACTIVE));
	struct subnet_stat t;
	char *out;

	CHECK(r.n == 4);
	if (r.n == 4) {
		/* File order, with the shared network's subnets together. */
		CHECK(r.st[0].net == 0xc0a80a00 && r.st[3].net == 0xac100000);
		CHECK(r.st[1].s->share == r.st[2].s->share);
		CHECK_STR(r.st[1].s->share_name, "office lan");
		CHECK(r.st[1].s->share_line == 4);
		subnets_total(&r.st[1], 2, &t);
		CHECK(t.size == 508 && t.range == 20 && t.leased == 2 &&
		    t.free == 18 && t.nsubnet == 2);
	}
	out = table(&r, 0);
	CHECK_STR(out,
	    "Subnet               Size  Fixed  "
	    "Range  Leased  Free  Used  Unused\n"
	    "192.168.10.0/24       254      1  "
	    "  101       1   100    0%     152\n"
	    "10.0.0.0/24           254      0  "
	    "   10       1     9   10%     244\n"
	    "10.0.1.0/24           254      0  "
	    "   10       1     9   10%     244\n"
	    "office lan (total)    508      0  "
	    "   20       2    18   10%     488\n"
	    "172.16.0.0/16       65534      0  "
	    "    0       0     0     -   65534\n");
	free(out);
	out = table(&r, 1);
	CHECK_STR(out,
	    "network,netmask,prefix,shared_network,size,fixed,range,leased,"
	    "abandoned,free,unused,outside_range\n"
	    "192.168.10.0,255.255.255.0,24,,254,1,101,1,0,100,152,0\n"
	    "10.0.0.0,255.255.255.0,24,office lan,254,0,10,1,0,9,244,0\n"
	    "10.0.1.0,255.255.255.0,24,office lan,254,0,10,1,0,9,244,0\n"
	    "172.16.0.0,255.255.0.0,16,,65534,0,0,0,0,0,65534,0\n");
	free(out);
	done(&r);
}

static void
test_table_without_leases(void)
{
	struct result r = stats(shared_conf, NULL);
	char *out;

	out = table(&r, 0);
	CHECK(strstr(out, "192.168.10.0/24       254      1    101"
	    "       -     -     -     152\n") != NULL);
	free(out);
	out = table(&r, 1);
	CHECK(strstr(out, "192.168.10.0,255.255.255.0,24,,254,1,101,,,,152,\n")
	    != NULL);
	free(out);
	done(&r);
}

/* Abandoned and outside-range columns appear only when they have some. */
static void
test_extra_columns(void)
{
	struct result r = stats(
	    "subnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.1 10.0.0.10; "
	    "}\n"
	    "subnet 10.0.1.0 netmask 255.0.255.0 { }\n",
	    LEASE_AS("10.0.0.1", ACTIVE, "00:00:00:00:00:09", "\tabandoned;\n")
	    LEASE("10.0.0.50", ACTIVE));
	char *out = table(&r, 0);

	CHECK_STR(out,
	    "Subnet                 Size  Fixed  Range  Leased  Abandoned  Free"
	    "  Used  Unused  Outside range\n"
	    "10.0.0.0/24             254      0     10       0          1     9"
	    "   10%     244              1\n"
	    "10.0.1.0/255.0.255.0  65534      0      0       0          0     0"
	    "     -   65534              0\n");
	free(out);
	done(&r);
}

static void
test_empty(void)
{
	struct result r = stats("# nothing\n", NULL);
	char *out;

	CHECK(r.n == 0 && r.st == NULL);
	out = table(&r, 0);
	CHECK_STR(out, "Subnet  Size  Fixed  Range  Leased  Free  Used  "
	    "Unused\n");
	free(out);
	done(&r);
}

int
main(void)
{
	test_sizes();
	test_ranges();
	test_fixed_and_unused();
	test_leases();
	test_first_subnet_wins();
	test_shared_networks();
	test_table_without_leases();
	test_extra_columns();
	test_empty();
	printf("test_subnets: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
