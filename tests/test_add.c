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
 * Unit tests for dhcptool add: the checks on each answer, the suggested
 * address, and where and how the new host block goes into the text.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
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
#define NOW	1767225600LL	/* 2026-01-01 00:00:00 UTC */
/* The file and leases at NOW, with no addresses of this machine. */
#define CTX(c, l)	(&(struct add_ctx){ (c), (l), NOW, NULL, 0 })

#define LEASE_AS(ip, ends, mac, extra)					\
	"lease " ip " {\n"						\
	"\tstarts 4 2025/12/01 00:00:00 UTC;\n"				\
	"\tends 4 " ends " 00:00:00 UTC;\n"				\
	"\thardware ethernet " mac ";\n"				\
	extra								\
	"}\n"
#define ACTIVE	"2099/01/01"
#define EXPIRED	"2000/01/01"

static const char home[] =
    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"		/* 1 */
    "        range 192.168.10.100 192.168.10.200;\n"
    "\t\toption routers 192.168.10.1;\n"
    "\t\toption domain-name-servers 192.168.10.9, 192.168.10.10;\n"
    "        host pi {\n"					/* 5 */
    "                hardware ethernet 00:00:5e:00:53:06;\n"
    "                fixed-address 192.168.10.2;\n"
    "        }\n"
    "}\n"
    "subnet 10.0.0.0 netmask 255.255.255.252 { }\n";		/* 10 */

static struct conf_list *
conf(const char *text)
{
	struct conf_list *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1)
		exit(1);
	if (c->problems_total != 0) {
		fprintf(stderr, "conf problem at %zu: %s\n",
		    c->problems[0].line, c->problems[0].msg);
		failures++;
	}
	return c;
}

static struct lease_list *
leases(const char *text)
{
	struct lease_list *l = calloc(1, sizeof(*l));

	if (l == NULL || lease_parse(text, strlen(text), l) == -1)
		exit(1);
	return l;
}

static void
conf_done(struct conf_list *c)
{
	conf_list_free(c);
	free(c);
}

static void
leases_done(struct lease_list *l)
{
	lease_list_free(l);
	free(l);
}

static int
refused(int rv, const char *why, const char *part)
{
	if (rv == -1 && strstr(why, part) != NULL)
		return 1;
	fprintf(stderr, "  wanted a refusal with \"%s\"; got %d \"%s\"\n",
	    part, rv, rv == -1 ? why : "");
	return 0;
}

static void
test_mac(void)
{
	struct conf_list *c = conf(home);
	uint8_t hw[6];
	char why[ADD_WHY_LEN];

	CHECK(add_check_mac(c, "00:1a:2b:3c:4d:5e", hw, why,
	    sizeof(why)) == 0 &&
	    hw[1] == 0x1a && hw[5] == 0x5e);
	CHECK(add_check_mac(c, "00-1A-2B-3C-4D-5E", hw, why,
	    sizeof(why)) == 0 &&
	    hw[1] == 0x1a);
	CHECK(add_check_mac(c, "0:1:2:3:4:5", hw, why, sizeof(why)) == 0 &&
	    hw[5] == 5);
	CHECK(refused(add_check_mac(c, "00:1a:2b:3c:4d", hw, why,
	    sizeof(why)), why, "is not a MAC address"));
	CHECK(refused(add_check_mac(c, "00:1a:2b:3c:4d:5e:6f", hw, why,
	    sizeof(why)), why, "is not a MAC address"));
	CHECK(refused(add_check_mac(c, "zz", hw, why, sizeof(why)), why,
	    "\"zz\" is not a MAC address"));
	CHECK(refused(add_check_mac(c, "", hw, why, sizeof(why)), why,
	    "is not a MAC address"));
	CHECK(refused(add_check_mac(c, "00:00:5E:00:53:06", hw, why,
	    sizeof(why)), why, "00:00:5e:00:53:06 is already the hardware "
	    "address of host pi (line 5)"));
	conf_done(c);
}

static void
test_name(void)
{
	struct conf_list *c = conf(home);
	char why[ADD_WHY_LEN], longname[300];

	CHECK(add_check_name(c, "kitchen-ipad", why, sizeof(why)) == 0);
	CHECK(add_check_name(c, "a_b.home.arpa", why, sizeof(why)) == 0);
	CHECK(refused(add_check_name(c, "", why, sizeof(why)), why,
	    "a host name is needed"));
	CHECK(refused(add_check_name(c, "kitchen ipad", why, sizeof(why)), why,
	    "is not a host name"));
	CHECK(refused(add_check_name(c, "a..b", why, sizeof(why)), why,
	    "is not a host name"));
	CHECK(refused(add_check_name(c, "PI", why, sizeof(why)), why,
	    "host pi is already declared on line 5"));
	memset(longname, 'a', 254);
	longname[254] = '\0';
	CHECK(refused(add_check_name(c, longname, why, sizeof(why)), why,
	    "is not a host name"));
	conf_done(c);
}

static void
test_ip(void)
{
	struct conf_list *c = conf(home);
	struct lease_list *l = leases(
	    LEASE_AS("192.168.10.50", ACTIVE, "00:00:00:00:00:01", "")
	    LEASE_AS("192.168.10.51", EXPIRED, "00:00:00:00:00:01", ""));
	const uint8_t me[6] = { 0, 0, 0, 0, 0, 2 };
	const uint8_t other[6] = { 0, 0, 0, 0, 0, 1 };
	char why[ADD_WHY_LEN];
	uint32_t ip;

	CHECK(add_check_ip(CTX(c, l), me, NULL, "192.168.10.3",
	    &ip, why, sizeof(why)) == 0 && ip == IP(192, 168, 10, 3));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10",
	    &ip, why, sizeof(why)), why, "is not an IP address"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "10.9.9.9",
	    &ip, why, sizeof(why)), why,
	    "10.9.9.9 is in no subnet of this file"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.0",
	    &ip, why, sizeof(why)), why,
	    "is the network address of the subnet on line 1"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.255",
	    &ip, why, sizeof(why)), why, "is the broadcast address"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.100",
	    &ip, why, sizeof(why)), why, "is inside the dynamic range "
	    "192.168.10.100-192.168.10.200 (line 2)"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.200",
	    &ip, why, sizeof(why)), why, "inside the dynamic range"));
	CHECK(add_check_ip(CTX(c, l), me, NULL, "192.168.10.99",
	    &ip, why, sizeof(why)) == 0);
	CHECK(add_check_ip(CTX(c, l), me, NULL, "192.168.10.201",
	    &ip, why, sizeof(why)) == 0);
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.2",
	    &ip, why, sizeof(why)), why,
	    "is already the fixed-address of host pi (line 5)"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.1",
	    &ip, why, sizeof(why)), why, "is named in an option statement"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.10",
	    &ip, why, sizeof(why)), why, "is named in an option statement"));
	CHECK(refused(add_check_ip(CTX(c, l), me, NULL, "192.168.10.50",
	    &ip, why, sizeof(why)), why,
	    "192.168.10.50 is leased to 00:00:00:00:00:01 "
	    "until 2099-01-01 00:00:00 UTC"));
	/* Its own lease, and an expired one, do not stand in the way. */
	CHECK(add_check_ip(CTX(c, l), other, NULL, "192.168.10.50",
	    &ip, why, sizeof(why)) == 0);
	CHECK(add_check_ip(CTX(c, l), me, NULL, "192.168.10.51",
	    &ip, why, sizeof(why)) == 0);
	CHECK(add_check_ip(CTX(c, NULL), me, NULL, "192.168.10.50",
	    &ip, why, sizeof(why)) == 0);
	leases_done(l);
	conf_done(c);
}

static void
test_host_name_and_ntp(void)
{
	char why[ADD_WHY_LEN], big[300];
	char ntp[ADD_NTP_MAX][CONF_NAME_MAX + 1];
	size_t n;
	int names;

	CHECK(add_check_host_name("Kitchen iPad", why, sizeof(why)) == 0);
	CHECK(refused(add_check_host_name("", why, sizeof(why)), why,
	    "must be 1 to 255 characters"));
	CHECK(refused(add_check_host_name("a\"b", why, sizeof(why)), why,
	    "may not hold quotes"));
	CHECK(refused(add_check_host_name("a\\b", why, sizeof(why)), why,
	    "backslashes"));
	CHECK(refused(add_check_host_name("a\tb", why, sizeof(why)), why,
	    "control characters"));
	memset(big, 'x', 256);
	big[256] = '\0';
	CHECK(refused(add_check_host_name(big, why, sizeof(why)), why,
	    "1 to 255"));

	CHECK(add_check_ntp("", ntp, &n, &names, why, sizeof(why)) == 0 &&
	    n == 0 && !names);
	CHECK(add_check_ntp("192.168.10.1", ntp, &n, &names, why,
	    sizeof(why)) == 0 && n == 1 && !names);
	CHECK_STR(ntp[0], "192.168.10.1");
	/* Addresses are written the usual way: 010.0.0.1 is 10.0.0.1. */
	CHECK(add_check_ntp(" 010.0.0.1, 10.0.0.2 10.0.0.3,", ntp, &n, &names,
	    why, sizeof(why)) == 0 && n == 3 && !names);
	CHECK_STR(ntp[0], "10.0.0.1");
	CHECK_STR(ntp[2], "10.0.0.3");
	/* Names are taken, and flagged: dhcpd looks them up at start. */
	CHECK(add_check_ntp("10.0.0.1, pool.ntp.org", ntp, &n, &names, why,
	    sizeof(why)) == 0 && n == 2 && names);
	CHECK_STR(ntp[1], "pool.ntp.org");
	CHECK(refused(add_check_ntp("10.0.0.300", ntp, &n, &names, why,
	    sizeof(why)), why, "\"10.0.0.300\" is not an IP address or host "
	    "name"));
	CHECK(refused(add_check_ntp("ntp..org", ntp, &n, &names, why,
	    sizeof(why)), why, "is not an IP address or host name"));
	CHECK(refused(add_check_ntp("1.1.1.1 1.1.1.2 1.1.1.3 1.1.1.4 1.1.1.5 "
	    "1.1.1.6 1.1.1.7 1.1.1.8 1.1.1.9", ntp, &n, &names, why,
	    sizeof(why)), why, "at most 8 NTP servers"));
}

/* Where option ntp-servers reaches a host put directly in a subnet. */
static void
test_subnet_ntp(void)
{
	struct conf_list *c;

	c = conf("subnet 10.0.0.0 netmask 255.255.255.0 { }\n"
	    "subnet 10.0.1.0 netmask 255.255.255.0 {\n"
	    "\toption ntp-servers 10.0.1.1;\n}\n"
	    "shared-network lab {\n"
	    "\tsubnet 10.0.2.0 netmask 255.255.255.0 { }\n"
	    "\toption ntp-servers 10.0.2.1;\n"
	    "\tsubnet 10.0.3.0 netmask 255.255.255.0 { }\n"
	    "}\n"
	    "subnet 10.0.4.0 netmask 255.255.255.0 {\n"
	    "\tgroup { option ntp-servers 10.0.4.1; }\n}\n");
	CHECK(c->nsubnet == 5);
	if (c->nsubnet == 5) {
		CHECK(!conf_subnet_has_ntp(c, &c->subnet[0]));
		CHECK(conf_subnet_has_ntp(c, &c->subnet[1]));
		/* Before and after the statement in the shared-network. */
		CHECK(conf_subnet_has_ntp(c, &c->subnet[2]));
		CHECK(conf_subnet_has_ntp(c, &c->subnet[3]));
		/* A group's options do not reach a host outside it. */
		CHECK(!conf_subnet_has_ntp(c, &c->subnet[4]));
	}
	conf_done(c);

	c = conf("option ntp-servers 192.0.2.1;\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 { }\n");
	CHECK(c->nsubnet == 1 && c->ntp_global &&
	    conf_subnet_has_ntp(c, &c->subnet[0]));
	conf_done(c);

	/* What the servers are and where they come from: the nearest. */
	c = conf("option ntp-servers pool.ntp.org;\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\toption ntp-servers 10.0.0.1,10.0.0.2 ;\n}\n"
	    "shared-network lab {\n"
	    "\toption ntp-servers 10.0.2.1;\n"
	    "\tsubnet 10.0.2.0 netmask 255.255.255.0 { }\n"
	    "}\n"
	    "subnet 10.0.3.0 netmask 255.255.255.0 { }\n");
	CHECK(c->nsubnet == 3);
	if (c->nsubnet == 3) {
		const char *from, *v;

		v = conf_subnet_ntp(c, &c->subnet[0], &from);
		CHECK(v != NULL && strcmp(v, "10.0.0.1, 10.0.0.2") == 0 &&
		    strcmp(from, "subnet") == 0);
		v = conf_subnet_ntp(c, &c->subnet[1], &from);
		CHECK(v != NULL && strcmp(v, "10.0.2.1") == 0 &&
		    strcmp(from, "shared network") == 0);
		v = conf_subnet_ntp(c, &c->subnet[2], &from);
		CHECK(v != NULL && strcmp(v, "pool.ntp.org") == 0 &&
		    strcmp(from, "file") == 0);
	}
	conf_done(c);
	c = conf("subnet 10.0.0.0 netmask 255.255.255.0 { }\n");
	{
		const char *from = "x";

		CHECK(conf_subnet_ntp(c, &c->subnet[0], &from) == NULL &&
		    from == NULL);
	}
	conf_done(c);
}

/* Choosing among subnets: suggestions in one, free counts. */
static void
test_subnet_choice(void)
{
	struct conf_list *c = conf(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.200;\n"
	    "\toption routers 10.0.0.1;\n"
	    "\thost a { hardware ethernet 0:0:0:0:0:1; "
	    "fixed-address 10.0.0.2; }\n"
	    "}\n"
	    "subnet 10.0.1.0 netmask 255.255.255.248 "
	    "{ range 10.0.1.4 10.0.1.6; }\n"
	    "subnet 10.0.2.0 netmask 255.255.255.252 "
	    "{ range 10.0.2.1 10.0.2.2; }\n"
	    "subnet 10.0.3.0 netmask 255.0.255.0 { }\n");
	struct lease_list *l = leases(
	    LEASE_AS("10.0.0.3", ACTIVE, "00:00:00:00:00:09", "")
	    LEASE_AS("10.0.1.1", ACTIVE, "00:00:00:00:00:08", "")
	    LEASE_AS("10.0.0.150", ACTIVE, "00:00:00:00:00:07", ""));
	const uint8_t me[6] = { 0, 0, 0, 0, 0, 2 };
	char why[ADD_WHY_LEN];
	uint32_t ip;

	/* 254 usable, less 101 in the range, .1 router, .2 fixed, .3 leased. */
	CHECK(add_free_count(CTX(c, l), 0) == 254 - 101 - 3);
	CHECK(add_free_count(CTX(c, NULL), 0) == 254 - 101 - 2);
	/* .1-.6 usable, .4-.6 the range, .1 leased: .2 and .3. */
	CHECK(add_free_count(CTX(c, l), 1) == 2);
	CHECK(add_free_count(CTX(c, l), 2) == 0);
	CHECK(add_free_count(CTX(c, l), 3) == -1);
	CHECK(add_free_count(CTX(c, l), 4) == -1);

	CHECK(add_suggest_in(CTX(c, l), 1, &ip) == 0 &&
	    ip == IP(10, 0, 1, 2));
	CHECK(add_suggest_in(CTX(c, l), 2, &ip) == -1);
	CHECK(add_suggest_in(CTX(c, l), 0, &ip) == 0 &&
	    ip == IP(10, 0, 0, 4));

	CHECK(add_check_ip(CTX(c, l), me, &c->subnet[1], "10.0.1.3",
	    &ip, why, sizeof(why)) == 0);
	CHECK(refused(add_check_ip(CTX(c, l), me, &c->subnet[1],
	    "10.0.0.4", &ip, why, sizeof(why)), why, "10.0.0.4 is not in the "
	    "subnet you chose, 10.0.1.0 netmask 255.255.255.248 (line 6)"));
	leases_done(l);
	conf_done(c);
}

static void
test_suggest(void)
{
	struct conf_list *c = conf(home);
	struct lease_list *l = leases(
	    LEASE_AS("192.168.10.3", ACTIVE, "00:00:00:00:00:01", "")
	    LEASE_AS("192.168.10.4", EXPIRED, "00:00:00:00:00:02",
	    "\tabandoned;\n")
	    LEASE_AS("192.168.10.5", EXPIRED, "00:00:00:00:00:03", ""));
	uint32_t ip = 0;

	/* .1 router, .2 fixed, .3 leased, .4 abandoned; .5 expired is free. */
	CHECK(add_suggest_ip(CTX(c, l), 0, &ip) == 0 &&
	    ip == IP(192, 168, 10, 5));
	CHECK(add_suggest_ip(CTX(c, NULL), 0, &ip) == 0 &&
	    ip == IP(192, 168, 10, 3));
	/* This machine's own addresses are never suggested, nor accepted. */
	{
		const uint32_t mine[] = {
			IP(192, 168, 10, 3), IP(127, 0, 0, 1)
		};
		const struct add_ctx x = { c, NULL, NOW, mine, 2 };
		const uint8_t hw[6] = { 2, 0, 0, 0, 0, 9 };
		char why[ADD_WHY_LEN];

		CHECK(add_suggest_ip(&x, 0, &ip) == 0 &&
		    ip == IP(192, 168, 10, 4));
		CHECK(refused(add_check_ip(&x, hw, NULL,
		    "192.168.10.3", &ip, why, sizeof(why)), why,
		    "192.168.10.3 is this machine's own address"));
		CHECK(add_free_count(&x, 0) ==
		    add_free_count(CTX(c, NULL), 0) - 1);
	}
	/* Near an address in the /30: its first usable one. */
	CHECK(add_suggest_ip(CTX(c, l), IP(10, 0, 0, 2), &ip) == 0 &&
	    ip == IP(10, 0, 0, 1));
	leases_done(l);
	conf_done(c);

	/* A full subnet passes the turn to the next; none free gives -1. */
	c = conf("subnet 10.0.0.0 netmask 255.255.255.252 {\n"
	    "\trange 10.0.0.1 10.0.0.2;\n}\n"
	    "subnet 10.0.1.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.1.1 10.0.1.200;\n}\n");
	CHECK(add_suggest_ip(CTX(c, NULL), IP(10, 0, 0, 1), &ip) == 0 &&
	    ip == IP(10, 0, 1, 201));
	conf_done(c);
	c = conf("subnet 10.0.0.0 netmask 255.255.255.252 {\n"
	    "\trange 10.0.0.1 10.0.0.2;\n}\n");
	CHECK(add_suggest_ip(CTX(c, NULL), 0, &ip) == -1);
	conf_done(c);
	c = conf("# no subnets\n");
	CHECK(add_suggest_ip(CTX(c, NULL), 0, &ip) == -1);
	conf_done(c);
	/* A /31 has no network address to skip; other masks are skipped. */
	c = conf("subnet 10.0.0.0 netmask 255.0.255.0 { }\n"
	    "subnet 10.0.0.0 netmask 255.255.255.254 { }\n");
	CHECK(add_suggest_ip(CTX(c, NULL), 0, &ip) == 0 &&
	    ip == IP(10, 0, 0, 0));
	conf_done(c);
	/* The range runs to the end of the subnet. */
	c = conf("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.1 10.0.0.254;\n}\n");
	CHECK(add_suggest_ip(CTX(c, NULL), 0, &ip) == -1);
	conf_done(c);
}

static void
test_name_from_and_lease_of(void)
{
	char out[CONF_NAME_MAX + 1];
	struct lease_list *l;
	const struct lease *le;
	const uint8_t hw[6] = { 0, 0, 0, 0, 0, 1 }, none[6] = { 0 };

	add_name_from("Kitchen iPad", out, sizeof(out));
	CHECK_STR(out, "kitchen-ipad");
	add_name_from("--Alice's  MacBook Pro--", out, sizeof(out));
	CHECK_STR(out, "alice-s-macbook-pro");
	add_name_from("a_b.c", out, sizeof(out));
	CHECK_STR(out, "a_b-c");
	add_name_from("\xc3\xa9t\xc3\xa9", out, sizeof(out));
	CHECK_STR(out, "t");
	add_name_from("!!!", out, sizeof(out));
	CHECK_STR(out, "");
	add_name_from("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
	    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", out, sizeof(out));
	CHECK(strlen(out) == 63);

	l = leases(
	    LEASE_AS("10.0.0.5", "2099/01/01", "00:00:00:00:00:01", "")
	    LEASE_AS("10.0.0.6", "2099/06/01", "00:00:00:00:00:01", "")
	    LEASE_AS("10.0.0.7", EXPIRED, "00:00:00:00:00:01", ""));
	le = add_lease_of(l, NOW, hw);
	CHECK(le != NULL && le->ip == IP(10, 0, 0, 6));
	CHECK(add_lease_of(l, NOW, none) == NULL);
	CHECK(add_lease_of(NULL, NOW, hw) == NULL);
	leases_done(l);
}

static void
entry(struct add_entry *e, const char *name, uint32_t ip)
{
	memset(e, 0, sizeof(*e));
	snprintf(e->name, sizeof(e->name), "%s", name);
	e->hw[0] = 0x3c;
	e->hw[5] = 0x56;
	e->ip = ip;
	snprintf(e->host_name, sizeof(e->host_name), "%s", name);
}

/* The host the last insert() put the new one after, or "". */
static char after[CONF_NAME_MAX + 1];

/*
 * Insert e into text; the result must read back with one more host, no
 * problems, and the new host on the line the place gave.  Returns the new
 * text (malloc'd).  p->after points into a list that is freed: use after[].
 */
static char *
insert(const char *text, const struct add_entry *e, struct add_place *p)
{
	struct conf_list *c = conf(text), *r;
	char why[ADD_WHY_LEN], *out;
	size_t len, i;
	int found = 0;

	if (add_find_place(text, strlen(text), c, e->ip, p, why,
	    sizeof(why)) == -1) {
		fprintf(stderr, "add_find_place: %s\n", why);
		exit(1);
	}
	if ((out = add_insert(text, strlen(text), e, p, &len)) == NULL)
		exit(1);
	CHECK(strlen(out) == len);
	r = calloc(1, sizeof(*r));
	if (r == NULL || conf_parse(out, len, r) == -1)
		exit(1);
	CHECK(r->problems_total == 0 && r->n == c->n + 1);
	for (i = 0; i < r->n; i++)
		if (strcmp(r->v[i].name, e->name) == 0) {
			found = 1;
			CHECK(r->v[i].line == p->line);
			CHECK(r->v[i].naddr == 1 &&
			    r->v[i].addr[0].ip == e->ip);
			CHECK(r->v[i].hw_len == 6 && r->v[i].hw[0] == 0x3c);
		}
	CHECK(found);
	snprintf(after, sizeof(after), "%s", p->after ? p->after->name : "");
	p->after = NULL;
	conf_done(r);
	conf_done(c);
	return out;
}

static void
test_after_last_host(void)
{
	struct add_entry e;
	struct add_place p;
	char *out;

	entry(&e, "ipad", IP(192, 168, 10, 3));
	snprintf(e.ntp[0], sizeof(e.ntp[0]), "192.168.10.1");
	snprintf(e.ntp[1], sizeof(e.ntp[1]), "192.168.10.9");
	e.nntp = 2;
	out = insert(home, &e, &p);
	CHECK(strcmp(after, "pi") == 0);
	CHECK(p.line == 9);
	CHECK_STR(out,
	    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
	    "        range 192.168.10.100 192.168.10.200;\n"
	    "\t\toption routers 192.168.10.1;\n"
	    "\t\toption domain-name-servers 192.168.10.9, 192.168.10.10;\n"
	    "        host pi {\n"
	    "                hardware ethernet 00:00:5e:00:53:06;\n"
	    "                fixed-address 192.168.10.2;\n"
	    "        }\n"
	    "        host ipad {\n"
	    "                hardware ethernet 3c:00:00:00:00:56;\n"
	    "                fixed-address 192.168.10.3;\n"
	    "                option host-name \"ipad\";\n"
	    "                option ntp-servers 192.168.10.1, 192.168.10.9;\n"
	    "        }\n"
	    "}\n"
	    "subnet 10.0.0.0 netmask 255.255.255.252 { }\n");
	free(out);

	/* Tabs are copied, a comment after "}" stays with its host. */
	out = insert(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\thost a {\n"
	    "\t\tfixed-address 10.0.0.5;\n"
	    "\t\thardware ethernet 0:0:0:0:0:1;\n"
	    "\t} # the printer\n"
	    "\thost b { hardware ethernet 0:0:0:0:0:2; } # one line\n"
	    "}\n", (entry(&e, "c", IP(10, 0, 0, 7)), &e), &p);
	CHECK(strcmp(after, "b") == 0);
	CHECK(strstr(out, "} # one line\n\thost c {\n\t\thardware ethernet "
	    "3c:00:00:00:00:56;\n\t\tfixed-address 10.0.0.7;\n\t\toption "
	    "host-name \"c\";\n\t}\n}\n") != NULL);
	free(out);

	/* Something after the "}" on its line: the block starts a new line. */
	out = insert(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "  host a { hardware ethernet 0:0:0:0:0:1; } }\n",
	    (entry(&e, "c", IP(10, 0, 0, 7)), &e), &p);
	CHECK(p.newline_before && p.line == 3);
	CHECK(strstr(out, "0:0:0:0:0:1; }\n  host c {\n") != NULL);
	free(out);

	/* The inner lines copy the host's own, even when they do not follow. */
	out = insert(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "  host a {\n"
	    "\thardware ethernet 0:0:0:0:0:1;\n"
	    "  }\n"
	    "}\n", (entry(&e, "c", IP(10, 0, 0, 7)), &e), &p);
	CHECK(strstr(out, "  host c {\n\thardware ethernet 3c:00:00:00:00:56;\n"
	    "\tfixed-address 10.0.0.7;\n") != NULL);
	free(out);

	/* The last host directly in the subnet, not one in a group. */
	out = insert(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "  host a { hardware ethernet 0:0:0:0:0:1; }\n"
	    "  group {\n"
	    "    host g { hardware ethernet 0:0:0:0:0:2; }\n"
	    "  }\n"
	    "}\n", (entry(&e, "c", IP(10, 0, 0, 7)), &e), &p);
	CHECK(strcmp(after, "a") == 0);
	CHECK(p.line == 3);
	free(out);
}

static void
test_no_host_yet(void)
{
	struct add_entry e;
	struct add_place p;
	char *out;

	entry(&e, "c", IP(10, 0, 0, 7));
	/* Indented as the subnet's statements, before its "}". */
	out = insert(
	    "  subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "      range 10.0.0.100 10.0.0.200;\n"
	    "  }\n", &e, &p);
	CHECK(after[0] == '\0' && p.line == 3);
	CHECK_STR(out,
	    "  subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "      range 10.0.0.100 10.0.0.200;\n"
	    "      host c {\n"
	    "          hardware ethernet 3c:00:00:00:00:56;\n"
	    "          fixed-address 10.0.0.7;\n"
	    "          option host-name \"c\";\n"
	    "      }\n"
	    "  }\n");
	free(out);

	/* A subnet on one line is opened up. */
	e.host_name[0] = '\0';
	out = insert("\tsubnet 10.0.0.0 netmask 255.255.255.0 { range "
	    "10.0.0.100 10.0.0.200; }\n# end\n", &e, &p);
	CHECK_STR(out,
	    "\tsubnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.100 "
	    "10.0.0.200;\n"
	    "\t\thost c {\n"
	    "\t\t\thardware ethernet 3c:00:00:00:00:56;\n"
	    "\t\t\tfixed-address 10.0.0.7;\n"
	    "\t\t}\n"
	    "\t}\n"
	    "# end\n");
	free(out);

	/* An empty subnet: one tab more than the subnet. */
	out = insert("subnet 10.0.0.0 netmask 255.255.255.0 {\n}\n", &e, &p);
	CHECK_STR(out, "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\thost c {\n\t\thardware ethernet 3c:00:00:00:00:56;\n"
	    "\t\tfixed-address 10.0.0.7;\n\t}\n}\n");
	free(out);

	/* Only a host inside a group: the new one goes in the subnet. */
	out = insert(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\tgroup { host g { hardware ethernet 0:0:0:0:0:2; } }\n"
	    "}\n", &e, &p);
	CHECK(after[0] == '\0' && p.line == 3);
	CHECK(strstr(out, "} }\n\thost c {\n") != NULL);
	free(out);
}

static void
test_place_refused(void)
{
	struct conf_list *c = conf(home);
	struct add_place p;
	char why[ADD_WHY_LEN];

	CHECK(refused(add_find_place(home, strlen(home), c, IP(10, 9, 9, 9), &p,
	    why, sizeof(why)), why, "10.9.9.9 is in no subnet of this file"));
	conf_done(c);
}

int
main(void)
{
	test_mac();
	test_name();
	test_ip();
	test_host_name_and_ntp();
	test_suggest();
	test_name_from_and_lease_of();
	test_subnet_ntp();
	test_subnet_choice();
	test_after_last_host();
	test_no_host_yet();
	test_place_refused();
	printf("test_add: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
