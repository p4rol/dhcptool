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
 * Unit tests for dhcptool check: the subnets and ranges the dhcpd.conf
 * reader records, and each check, with a case that must find something
 * and one that must not.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "conf.h"
#include "lease.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

#define IP(a, b, c, d)	((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | \
			    (uint32_t)(c) << 8 | (uint32_t)(d))

/* 2026-01-01 00:00:00 UTC; leases end in 2000 (expired) or 2099 (active). */
#define NOW	1767225600LL

#define LEASE(ip, ends, mac)						\
	"lease " ip " {\n"						\
	"\tstarts 4 2025/12/01 00:00:00 UTC;\n"				\
	"\tends 4 " ends " 00:00:00 UTC;\n"				\
	"\thardware ethernet " mac ";\n"				\
	"}\n"
#define ACTIVE	"2099/01/01"
#define EXPIRED	"2000/01/01"

/* One /24 with a range; host blocks follow from line 4. */
#define NET10								\
	"subnet 10.0.0.0 netmask 255.255.255.0 {\n"			\
	"\trange 10.0.0.100 10.0.0.200;\n"				\
	"}\n"

static struct conf_list *
conf(const char *text)
{
	struct conf_list *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1) {
		perror("conf");
		exit(1);
	}
	return c;
}

static void
dump(const struct findings *f)
{
	size_t i;

	for (i = 0; i < f->n; i++)
		fprintf(stderr, "  finding at %zu: %s\n", f->v[i].line,
		    f->v[i].msg);
}

/* Run the checks with a threshold for full ranges; leases may be NULL. */
static struct findings *
run_full(const char *conf_text, const char *leases_text, int full)
{
	struct conf_list *c = conf(conf_text);
	struct lease_list *l = NULL;
	struct findings *f = calloc(1, sizeof(*f));

	if (f == NULL)
		exit(1);
	if (c->problems_total != 0) {
		fprintf(stderr, "conf problem at %zu: %s\n",
		    c->problems[0].line, c->problems[0].msg);
		failures++;
	}
	if (leases_text != NULL) {
		if ((l = calloc(1, sizeof(*l))) == NULL ||
		    lease_parse(leases_text, strlen(leases_text), l) == -1)
			exit(1);
		if (l->problems_total != 0) {
			fprintf(stderr, "lease problem: %s\n",
			    l->problems[0].msg);
			failures++;
		}
	}
	if (check_run(c, l, "dhcpd.leases", NOW, full, f) == -1) {
		perror("check_run");
		exit(1);
	}
	conf_list_free(c);
	free(c);
	if (l != NULL) {
		lease_list_free(l);
		free(l);
	}
	return f;
}

static struct findings *
run(const char *conf_text, const char *leases_text)
{
	return run_full(conf_text, leases_text, CHECK_FULL_DEFAULT);
}

static void
done(struct findings *f)
{
	check_free(f);
	free(f);
}

/* Exactly n findings, and the first one at line with part in it. */
static int
expect(struct findings *f, size_t n, size_t line, const char *part)
{
	int ok = f->n == n && (n == 0 || (f->v[0].line == line &&
	    strstr(f->v[0].msg, part) != NULL));

	if (!ok) {
		fprintf(stderr, "  wanted %zu finding(s), the first at %zu "
		    "with \"%s\"; got:\n", n, line, part);
		dump(f);
	}
	done(f);
	return ok;
}

static void
test_subnets_read(void)
{
	struct conf_list *c = conf(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.200 10.0.0.100;\n"
	    "\trange dynamic-bootp 10.0.0.50;\n"
	    "\tgroup { range 10.0.0.60 10.0.0.61; }\n"
	    "}\n"
	    "shared-network office {\n"
	    "\tsubnet 192.168.1.0 netmask 255.255.255.0 { }\n"
	    "\tgroup { subnet 192.168.2.0 netmask 255.255.255.0 { } }\n"
	    "}\n"
	    "subnet 172.16.0.0 netmask 255.255.0.0 { }\n"
	    "range 10.0.0.1 10.0.0.2;\n");

	CHECK(c->problems_total == 0 && c->nsubnet == 4);
	if (c->nsubnet == 4) {
		const struct conf_subnet *s = c->subnet;

		CHECK(s[0].net == IP(10, 0, 0, 0) &&
		    s[0].mask == IP(255, 255, 255, 0) && s[0].line == 1);
		/* High-to-low turned round; a range in a group not dhcpd's. */
		CHECK(s[0].nrange == 2);
		if (s[0].nrange == 2) {
			CHECK(s[0].range[0].low == IP(10, 0, 0, 100) &&
			    s[0].range[0].high == IP(10, 0, 0, 200) &&
			    s[0].range[0].line == 2);
			CHECK(s[0].range[1].low == IP(10, 0, 0, 50) &&
			    s[0].range[1].high == IP(10, 0, 0, 50));
		}
		/* Subnets in a shared-network share it; others stand alone. */
		CHECK(s[1].share == s[2].share);
		CHECK(s[0].share != s[1].share && s[3].share != s[1].share &&
		    s[0].share != s[3].share);
	}
	conf_list_free(c);
	free(c);

	c = conf("subnet 10.0.0.0 255.255.255.0 { }\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.1 x;\n"
	    "\trange;\n"
	    "\trange 10.0.0.1 10.0.0.2 10.0.0.3;\n"
	    "}\n");
	CHECK(c->nsubnet == 1 && c->problems_total == 4);
	CHECK(c->nproblems == 4 && c->problems[0].line == 1 &&
	    strstr(c->problems[0].msg, "bad subnet declaration") != NULL &&
	    strstr(c->problems[1].msg, "bad range \"10.0.0.1 x\"") != NULL);
	conf_list_free(c);
	free(c);
}

static void
test_clean(void)
{
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:2; "
	    "fixed-address 10.0.0.11; }\n"
	    "host c { option dhcp-client-identifier \"c\"; }\n"
	    "host d { hardware ethernet d-ethers; "
	    "fixed-address d.home.arpa; }\n",
	    LEASE("10.0.0.10", ACTIVE, "00:00:00:00:00:01")
	    LEASE("10.0.0.150", ACTIVE, "00:00:00:00:00:09")), 0, 0, ""));
}

static void
test_fixed_twice(void)
{
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:2; fixed-address 10.0.0.11, "
	    "10.0.0.10; }\n", NULL),
	    1, 5, "host b: fixed-address 10.0.0.10 is also that of host a "
	    "(line 4)"));
	/* No hardware address: still two hosts. */
	CHECK(expect(run(NET10
	    "host a { option dhcp-client-identifier 1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { option dhcp-client-identifier 2; "
	    "fixed-address 10.0.0.10; }\n",
	    NULL), 1, 5, "also that of host a"));
	/* One host listing an address twice is not two hosts. */
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10, 10.0.0.10; }\n", NULL), 0, 0, ""));
}

static void
test_hardware_chain(void)
{
	/* Two networks, one address on each: what the chain is for. */
	CHECK(expect(run(NET10
	    "subnet 10.0.1.0 netmask 255.255.255.0 { }\n"
	    "host lan { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host wifi { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.1.10; }\n",
	    NULL), 0, 0, ""));
	/* Both on one network: the second is never given. */
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 00:00:00:00:00:01; "
	    "fixed-address 10.0.0.11; }\n",
	    NULL), 1, 5, "host b: dhcpd never gives fixed-address 10.0.0.11, "
	    "as host a (line 4) has the same hardware address "
	    "00:00:00:00:00:01"));
	/* Two subnets of one shared network count as one network. */
	CHECK(expect(run(
	    "shared-network office {\n"
	    "\tsubnet 10.0.0.0 netmask 255.255.255.0 { }\n"
	    "\tsubnet 10.0.1.0 netmask 255.255.255.0 { }\n"
	    "}\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.1.10; }\n",
	    NULL), 1, 6, "dhcpd never gives fixed-address 10.0.1.10"));
	/* Neither has an address: dhcpd takes the first. */
	CHECK(expect(run(
	    "host a { hardware ethernet 0:0:0:0:0:1; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:1; }\n", NULL),
	    1, 2, "host b is never used: host a (line 1)"));
	/* One with an address and one without: both are used. */
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:1; }\n", NULL), 0, 0, ""));
	/* Different hardware types are different addresses. */
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ipsec-tunnel 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.11; }\n",
	    NULL), 0, 0, ""));
}

static void
test_names(void)
{
	CHECK(expect(run(NET10
	    "host Printer { hardware ethernet 0:0:0:0:0:1; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:2; }\n"
	    "host printer { hardware ethernet 0:0:0:0:0:3; }\n", NULL),
	    1, 6, "host printer: the name is also declared on line 4"));
}

static void
test_address_and_subnets(void)
{
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.1.10; }\n",
	    NULL), 1, 4, "fixed-address 10.0.1.10 is in no subnet"));
	CHECK(expect(run(
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.1.10; }\n",
	    NULL), 1, 1, "is in no subnet"));
	/* A name is not looked up. */
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address a.home.arpa; }\n",
	    NULL), 0, 0, ""));
	/* dhcpd masks the subnet address, and so does the check. */
	CHECK(expect(run(
	    "subnet 10.0.0.7 netmask 255.255.255.0 { }\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n",
	    NULL), 0, 0, ""));
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.0; }\n",
	    NULL), 1, 4, "fixed-address 10.0.0.0 is the network address of "
	    "subnet 10.0.0.0 netmask 255.255.255.0 (line 1)"));
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.255; }\n",
	    NULL), 1, 4, "is the broadcast address of"));
	/* A /31 has no network or broadcast address. */
	CHECK(expect(run(
	    "subnet 10.0.0.0 netmask 255.255.255.254 { }\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.0; }\n",
	    NULL), 0, 0, ""));
}

static void
test_ranges(void)
{
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.100; }\n",
	    NULL), 1, 4, "host a: fixed-address 10.0.0.100 is inside the range "
	    "10.0.0.100-10.0.0.200 (line 2), so dhcpd may lease it"));
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.200; }\n",
	    NULL), 1, 4, "inside the range"));
	CHECK(expect(run(NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; fixed-address 10.0.0.99, "
	    "10.0.0.201; }\n", NULL), 0, 0, ""));
	CHECK(expect(run(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.250 10.0.1.5;\n"
	    "}\n", NULL),
	    1, 2, "range 10.0.0.250-10.0.1.5 is not inside subnet 10.0.0.0 "
	    "netmask 255.255.255.0 (line 1), so dhcpd will not start"));
}

static void
test_unmatchable_host(void)
{
	CHECK(expect(run(NET10 "host a { fixed-address 10.0.0.10; }\n", NULL),
	    1, 4, "host a has neither a hardware address nor a "
	    "dhcp-client-identifier"));
	CHECK(expect(run(NET10
	    "host a { Option DHCP-Client-Identifier \"a\"; "
	    "fixed-address 10.0.0.10; }\n", NULL), 0, 0, ""));
}

static void
test_lease_on_reserved_address(void)
{
	const char *c = NET10
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n";

	CHECK(expect(run(c, LEASE("10.0.0.10", ACTIVE, "00:00:00:00:00:09")),
	    1, 4, "host a: fixed-address 10.0.0.10 is leased to "
	    "00:00:00:00:00:09 until 2099-01-01 00:00:00 UTC "
	    "(dhcpd.leases line 1)"));
	/* Its own machine, an expired lease, or a later released record. */
	CHECK(expect(run(c, LEASE("10.0.0.10", ACTIVE, "00:00:00:00:00:01")),
	    0, 0, ""));
	CHECK(expect(run(c, LEASE("10.0.0.10", EXPIRED, "00:00:00:00:00:09")),
	    0, 0, ""));
	CHECK(expect(run(c, LEASE("10.0.0.10", ACTIVE, "00:00:00:00:00:09")
	    LEASE("10.0.0.10", EXPIRED, "00:00:00:00:00:09")), 0, 0, ""));
}

static void
test_reserved_client_with_dynamic_lease(void)
{
	const char *c = NET10
	    "subnet 10.0.1.0 netmask 255.255.255.0 "
	    "{ range 10.0.1.100 10.0.1.200; }\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.10; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:2; }\n";

	CHECK(expect(run(c, LEASE("10.0.0.150", ACTIVE, "00:00:00:00:00:01")),
	    1, 5, "host a has a dynamic lease on 10.0.0.150, on the same "
	    "network as its fixed-address: 00:00:00:00:00:01 until"));
	/* On another network the dynamic lease is expected. */
	CHECK(expect(run(c, LEASE("10.0.1.150", ACTIVE, "00:00:00:00:00:01")),
	    0, 0, ""));
	/* A host without a fixed-address gets dynamic leases. */
	CHECK(expect(run(c, LEASE("10.0.0.151", ACTIVE, "00:00:00:00:00:02")),
	    0, 0, ""));
	CHECK(expect(run(c, LEASE("10.0.0.150", EXPIRED, "00:00:00:00:00:01")),
	    0, 0, ""));
}

#define L1_8								\
	LEASE("10.0.0.1", ACTIVE, "00:00:00:00:01:01")			\
	LEASE("10.0.0.2", ACTIVE, "00:00:00:00:01:02")			\
	LEASE("10.0.0.3", ACTIVE, "00:00:00:00:01:03")			\
	LEASE("10.0.0.4", ACTIVE, "00:00:00:00:01:04")			\
	LEASE("10.0.0.5", ACTIVE, "00:00:00:00:01:05")			\
	LEASE("10.0.0.6", ACTIVE, "00:00:00:00:01:06")			\
	LEASE("10.0.0.7", ACTIVE, "00:00:00:00:01:07")			\
	LEASE("10.0.0.8", ACTIVE, "00:00:00:00:01:08")
#define L9	LEASE("10.0.0.9", ACTIVE, "00:00:00:00:01:09")
#define L10	LEASE("10.0.0.10", ACTIVE, "00:00:00:00:01:10")

static void
test_full_ranges(void)
{
	const char *c = "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.1 10.0.0.10;\n}\n";
	const char *shared = "shared-network lab {\n"
	    "\tsubnet 10.0.0.0 netmask 255.255.255.0 "
	    "{ range 10.0.0.1 10.0.0.10; }\n"
	    "\tsubnet 10.0.1.0 netmask 255.255.255.0 "
	    "{ range 10.0.1.1 10.0.1.10; }\n"
	    "}\n";

	CHECK(expect(run(c, L1_8), 0, 0, ""));
	CHECK(expect(run(c, L1_8 L9), 1, 1, "subnet 10.0.0.0/24: 90% of its "
	    "range is in use, 1 of 10 addresses free"));
	CHECK(expect(run(c, L1_8 L9 L10), 1, 1, "subnet 10.0.0.0/24: 100% of "
	    "its range is in use, no addresses free"));
	/* Expired leases free their addresses. */
	CHECK(expect(run(c, L1_8
	    LEASE("10.0.0.9", EXPIRED, "00:00:00:00:01:09")), 0, 0, ""));
	/* Another threshold; and without leases there is nothing to count. */
	CHECK(expect(run_full(c, L1_8, 80), 1, 1, "80% of its range"));
	CHECK(expect(run_full(c, LEASE("10.0.0.1", ACTIVE, "00:00:00:00:01:01"),
	    100), 0, 0, ""));
	CHECK(expect(run(c, NULL), 0, 0, ""));
	/* dhcpd gives out any range of a shared network: they count as one. */
	CHECK(expect(run(shared, L1_8 L9 L10), 0, 0, ""));
	CHECK(expect(run(shared, L1_8 L9 L10
	    LEASE("10.0.1.1", ACTIVE, "00:00:00:00:02:01")
	    LEASE("10.0.1.2", ACTIVE, "00:00:00:00:02:02")
	    LEASE("10.0.1.3", ACTIVE, "00:00:00:00:02:03")
	    LEASE("10.0.1.4", ACTIVE, "00:00:00:00:02:04")
	    LEASE("10.0.1.5", ACTIVE, "00:00:00:00:02:05")
	    LEASE("10.0.1.6", ACTIVE, "00:00:00:00:02:06")
	    LEASE("10.0.1.7", ACTIVE, "00:00:00:00:02:07")
	    LEASE("10.0.1.8", ACTIVE, "00:00:00:00:02:08")),
	    1, 1, "shared-network lab: 90% of its ranges are in use, 2 of 20 "
	    "addresses free"));
}

static void
test_order(void)
{
	struct findings *f = run(
	    "host z { fixed-address 10.9.9.9; }\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.9.9.9; }\n",
	    NULL);
	size_t i;

	/* Line 1: no hardware, no subnet; line 2: no subnet, same address. */
	CHECK(f->n == 4);
	for (i = 1; i < f->n; i++)
		CHECK(f->v[i - 1].line <= f->v[i].line);
	if (f->n == 4) {
		CHECK(strstr(f->v[0].msg, "neither") != NULL);
		CHECK(strstr(f->v[3].msg, "in no subnet") != NULL ||
		    strstr(f->v[2].msg, "in no subnet") != NULL);
	}
	done(f);
}

int
main(void)
{
	test_subnets_read();
	test_clean();
	test_fixed_twice();
	test_hardware_chain();
	test_names();
	test_address_and_subnets();
	test_ranges();
	test_unmatchable_host();
	test_lease_on_reserved_address();
	test_reserved_client_with_dynamic_lease();
	test_full_ranges();
	test_order();
	printf("test_check: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
