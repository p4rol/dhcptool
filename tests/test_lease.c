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
 * Unit tests for the lease reader, writer and reports.
 *
 * Tests marked "dhcpparser:" are regression tests for bugs in the program
 * dhcptool leases replaces; see CHANGELOG.md.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"
#include "report.h"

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

/* 2026-01-01 00:00:00 UTC; the fixtures use 2000 for past, 2099 for future. */
#define NOW	1767225600LL

static struct lease_list *
parse(const char *text)
{
	struct lease_list *l = calloc(1, sizeof(*l));

	if (l == NULL || lease_parse(text, strlen(text), l) == -1) {
		perror("parse");
		exit(1);
	}
	return l;
}

static void
done(struct lease_list *l)
{
	lease_list_free(l);
	free(l);
}

static int
has_problem(const struct lease_list *l, size_t line, const char *part)
{
	size_t i;

	for (i = 0; i < l->nproblems; i++)
		if (l->problems[i].line == line &&
		    strstr(l->problems[i].msg, part) != NULL)
			return 1;
	return 0;
}

static void
dump_problems(const struct lease_list *l)
{
	size_t i;

	for (i = 0; i < l->nproblems; i++)
		fprintf(stderr, "  problem at %zu: %s\n", l->problems[i].line,
		    l->problems[i].msg);
}

/* Exactly what dhcpd's write_lease() produces, uid and hostname included. */
static const char dhcpd_record[] =
    "lease 192.168.1.20 {\n"
    "\tstarts 4 2026/01/01 10:00:00 UTC;\n"
    "\tends 4 2099/01/01 10:00:00 UTC;\n"
    "\thardware ethernet 00:1a:2b:3c:4d:5e;\n"
    "\tuid 01:00:1a:2b:3c:4d:5e;\n"
    "\tclient-hostname \"laptop\";\n"
    "}\n";

static void
test_dhcpd_record(void)
{
	struct lease_list *l = parse(dhcpd_record);
	const struct lease *le = &l->v[0];

	CHECK(l->n == 1 && l->problems_total == 0);
	CHECK(le->ip == 0xc0a80114);
	CHECK(le->line == 1);
	CHECK(le->starts == NOW + 10 * 3600);
	CHECK(strcmp(le->hw_type, "ethernet") == 0 && le->hw_len == 6);
	CHECK(le->hw[0] == 0x00 && le->hw[5] == 0x5e);
	CHECK(le->uid_len == 7 && le->uid[0] == 0x01);
	CHECK(strcmp(le->client_hostname, "laptop") == 0);
	CHECK(le->flags == LEASE_HAS_CLIENT_HOSTNAME);
	done(l);
}

/*
 * dhcpparser: a record without uid or client-hostname made it read the
 * closing "}" and the next "lease" line as fields, losing the next lease and
 * printing uninitialised memory.
 */
static void
test_optional_lines(void)
{
	struct lease_list *l = parse(
	    "lease 10.0.0.1 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\thardware ethernet aa:aa:aa:aa:aa:01;\n"
	    "\tclient-hostname \"first\";\n"
	    "}\n"
	    "lease 10.0.0.2 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\thardware ethernet aa:aa:aa:aa:aa:02;\n"
	    "}\n"
	    "lease 10.0.0.10 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "}\n");

	CHECK(l->n == 3 && l->problems_total == 0);
	if (l->n == 3) {
		CHECK(l->v[0].uid_len == 0);
		CHECK(strcmp(l->v[0].client_hostname, "first") == 0);
		CHECK(l->v[1].flags == 0 && l->v[1].client_hostname[0] == '\0');
		CHECK(l->v[2].ip == 0x0a00000a && l->v[2].hw_len == 0);
	}
	done(l);
}

/* dhcpd writes "\n\tuid" after a hardware line it never ended: blank lines. */
static void
test_dhcpd_layout_quirks(void)
{
	struct lease_list *l = parse(
	    "lease 10.0.0.3 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\n"
	    "\tuid 01:02;\n"
	    "\tabandoned;\n"
	    "\tdynamic-bootp;\n"
	    "}\n");

	CHECK(l->n == 1 && l->problems_total == 0);
	CHECK(l->v[0].flags == (LEASE_ABANDONED | LEASE_BOOTP));
	done(l);
}

static void
test_any_order_and_old_time(void)
{
	struct lease_list *l = parse(
	    "# written by hand\r\n"
	    "lease 10.0.0.4 {\r\n"
	    "  client-hostname \"x\";\r\n"
	    "  ends 4 2099/01/01 00:00:00;\r\n"
	    "  hardware ethernet AA:B:cc:d:ee:ff;\r\n"
	    "  starts 4 2026/01/01 00:00:00;\r\n"
	    "}\r\n");

	CHECK(l->n == 1 && l->problems_total == 0);
	CHECK(l->v[0].starts == NOW);
	CHECK(l->v[0].hw[1] == 0x0b && l->v[0].hw[0] == 0xaa);
	done(l);
}

static void
test_times(void)
{
	int64_t t;
	char buf[LEASE_TIME_BUFSZ];
	const char *s;

#define T(str) (s = (str), lease_parse_time(s, strlen(s), &t))
	CHECK(T("4 1970/01/01 00:00:00 UTC") == 0 && t == 0);
	CHECK(T("3 2024/02/29 23:59:59 UTC") == 0 && t == 1709251199);
	CHECK(T("6 0000/01/01 00:00:00") == 0 && t == LEASE_TIME_MIN);
	CHECK(T("5 9999/12/31 23:59:59 UTC") == 0 && t == LEASE_TIME_MAX);
	CHECK(T("3 1969/12/31 23:59:59 UTC") == 0 && t == -1);
	CHECK(T("3 2023/02/29 00:00:00 UTC") == -1);
	CHECK(T("3 2100/02/29 00:00:00 UTC") == -1);
	CHECK(T("3 2000/02/29 00:00:00 UTC") == 0);
	CHECK(T("3 2024/01/01 24:00:00 UTC") == -1);
	CHECK(T("3 2024/01/01 00:60:00 UTC") == -1);
	CHECK(T("3 2024/01/01 00:00:60 UTC") == -1);
	CHECK(T("7 2024/01/01 00:00:00 UTC") == -1);
	CHECK(T("3 2024/1/01 00:00:00 UTC") == -1);
	CHECK(T("3 2024/01/01 00:00:00 GMT") == -1);
	CHECK(T("3 2024/01/01 00:00:00 UTC x") == -1);
	CHECK(T("2024/01/01 00:00:00") == -1);
	CHECK(T("never") == -1);
	CHECK(T("") == -1);
#undef T

	lease_format_time(1709251199, LEASE_TIME_DHCPD, buf, sizeof(buf));
	CHECK_STR(buf, "4 2024/02/29 23:59:59 UTC");
	lease_format_time(-1, LEASE_TIME_DHCPD, buf, sizeof(buf));
	CHECK_STR(buf, "3 1969/12/31 23:59:59 UTC");
	lease_format_time(LEASE_TIME_MIN, LEASE_TIME_ISO, buf, sizeof(buf));
	CHECK_STR(buf, "0000-01-01T00:00:00Z");
	lease_format_time(LEASE_TIME_MAX, LEASE_TIME_TABLE, buf, sizeof(buf));
	CHECK_STR(buf, "9999-12-31 23:59:59");
	lease_format_time(LEASE_TIME_MAX + 1, LEASE_TIME_TABLE, buf,
	    sizeof(buf));
	CHECK_STR(buf, "?");
}

static void
test_bad_headers(void)
{
	static const char *bad[] = {
		"lease 256.0.0.1 {", "lease 1.2.3 {", "lease 1.2.3.4.5 {",
		"lease 1.2.3.4", "lease 1.2.3.4 { x", "lease 1.2.3.4{",
		"lease 0001.2.3.4 {", "lease 1..3.4 {", "lease -1.2.3.4 {",
	};
	size_t i;
	char text[200];

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		struct lease_list *l;

		snprintf(text, sizeof(text), "%s\n"
		    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
		    "\tends 4 2099/01/01 00:00:00 UTC;\n}\n", bad[i]);
		l = parse(text);
		CHECK(l->n == 0 && l->problems_total == 1);
		CHECK(has_problem(l, 1, "bad lease line"));
		done(l);
	}
}

static void
test_bad_statements(void)
{
	static const struct {
		const char	*line;
		const char	*msg;
	} bad[] = {
		{ "\tstarts 4 2026/01/01 00:00:00 UTC", "no \";\"" },
		{ "\tbogus 1;", "unknown statement \"bogus\"" },
		{ "\tstarts 4 2026/01/01 00:00:00 UTC;", "starts given twice" },
		{ "\thardware ethernet "
		    "00:11:22:33:44:55:66:77:88:99:aa:bb:cc:dd:ee:ff:00;",
		    "bad hardware" },
		{ "\thardware ethernet 001:22;", "bad hardware" },
		{ "\thardware ethernet 00:11:;", "bad hardware" },
		{ "\thardware ethernet;", "bad hardware" },
		{ "\thardware ethernet 00:11 extra;", "bad hardware" },
		{ "\tuid zz;", "bad uid" },
		{ "\tuid \"\";", "uid empty" },
		{ "\tabandoned now;", "takes no value" },
		{ "\tclient-hostname two words;", "bad client-hostname" },
		{ "\tclient-hostname \"unclosed;", "bad client-hostname" },
		{ "\tclass;", "class without a name" },
		{ ";", "empty statement" },
		{ "\tends 4 2026/02/30 00:00:00 UTC;", "ends given twice" },
	};
	size_t i;
	char text[400];

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		struct lease_list *l;

		snprintf(text, sizeof(text), "lease 10.0.0.1 {\n"
		    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
		    "\tends 4 2099/01/01 00:00:00 UTC;\n"
		    "%s\n}\n"
		    "lease 10.0.0.2 {\n"
		    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
		    "\tends 4 2099/01/01 00:00:00 UTC;\n}\n", bad[i].line);
		l = parse(text);
		/* The bad record is skipped; the next one is still read. */
		CHECK(l->n == 1 && l->v[0].ip == 0x0a000002);
		CHECK(l->problems_total == 1);
		CHECK(has_problem(l, 4, bad[i].msg));
		if (!has_problem(l, 4, bad[i].msg)) {
			fprintf(stderr, "  case %zu: %s\n", i, bad[i].line);
			dump_problems(l);
		}
		done(l);
	}
}

static void
test_structure_problems(void)
{
	struct lease_list *l;

	/* No ends. */
	l = parse("lease 10.0.0.1 {\n\tstarts 4 2026/01/01 00:00:00 UTC;\n}\n");
	CHECK(l->n == 0 && has_problem(l, 1, "no ends time"));
	done(l);

	/* No starts. */
	l = parse("lease 10.0.0.1 {\n\tends 4 2026/01/01 00:00:00 UTC;\n}\n");
	CHECK(l->n == 0 && has_problem(l, 1, "no starts time"));
	done(l);

	/* A truncated file, as when dhcpd is part way through a write. */
	l = parse("lease 10.0.0.1 {\n\tstarts 4 2026/01/01 00:00:00 UTC;\n");
	CHECK(l->n == 0 && has_problem(l, 1, "before the end of the file"));
	done(l);

	/* A record left open by the next one. */
	l = parse("lease 10.0.0.1 {\n"
	    "lease 10.0.0.2 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n}\n");
	CHECK(l->n == 1 && l->v[0].ip == 0x0a000002);
	CHECK(has_problem(l, 1, "no \"}\" before line 2"));
	done(l);

	/* Text and braces outside a lease. */
	l = parse("}\nhello;\n# fine\n\n");
	CHECK(l->n == 0 && l->problems_total == 2);
	CHECK(has_problem(l, 1, "\"}\" outside a lease"));
	CHECK(has_problem(l, 2, "text outside a lease: \"hello;\""));
	done(l);

	/* A NUL byte skips its record only. */
	{
		static const char nul_text[] =
		    "lease 10.0.0.1 {\n\tuid 01\0;\n}\n";
		struct lease_list *m = calloc(1, sizeof(*m));

		CHECK(m != NULL &&
		    lease_parse(nul_text, sizeof(nul_text) - 1, m) == 0);
		CHECK(m->n == 0 && has_problem(m, 2, "NUL byte"));
		done(m);
	}

	/* Messages show bytes safely and stay short. */
	l = parse("\x1b[31m very long text that goes on and on "
	    "and on and on;\n");
	CHECK(l->problems_total == 1 &&
	    strstr(l->problems[0].msg, "\\033[31m") != NULL &&
	    strstr(l->problems[0].msg, "...") != NULL &&
	    strchr(l->problems[0].msg, '\x1b') == NULL);
	done(l);
}

static void
test_problem_cap(void)
{
	char *text = malloc(250 * 3 + 1);
	struct lease_list *l;
	int i;

	for (i = 0; i < 250; i++)
		memcpy(text + i * 3, "x;\n", 3);
	text[750] = '\0';
	l = parse(text);
	CHECK(l->nproblems == LEASE_PROBLEMS_MAX);
	CHECK(l->problems_total == 250);
	CHECK(l->problems[LEASE_PROBLEMS_MAX - 1].line == LEASE_PROBLEMS_MAX);
	done(l);
	free(text);
}

/* dhcpd writes any byte from 33 to 126 without escaping. */
static void
test_hostnames(void)
{
	struct lease_list *l = parse(
	    "lease 10.0.0.1 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\tclient-hostname \"a\"b;c\\d,e\";\n"
	    "\thostname bare-name.example;\n"
	    "}\n");
	char name[400];

	CHECK(l->n == 1 && l->problems_total == 0);
	CHECK(strcmp(l->v[0].client_hostname, "a\"b;c\\d,e") == 0);
	CHECK(strcmp(l->v[0].hostname, "bare-name.example") == 0);
	done(l);

	memset(name, 'h', sizeof(name));
	snprintf(name, sizeof(name), "lease 10.0.0.1 {\n\thostname \"");
	name[strlen(name)] = 'h';
	memcpy(name + 350, "\";\n}\n", 6);	/* 322 bytes of hostname */
	l = parse(name);
	CHECK(l->n == 0 && has_problem(l, 2, "longer than 255 bytes"));
	done(l);
}

static void
test_uid_forms(void)
{
	struct lease_list *l = parse(
	    "lease 10.0.0.1 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\tuid \"AB\";\n"
	    "}\n");

	CHECK(l->n == 1 && l->v[0].uid_len == 2 && l->v[0].uid[0] == 'A');
	done(l);
}

/* dhcpparser: a heap overflow once more than 1,024 records were kept. */
static void
test_many_records(void)
{
	const size_t n = 5000;
	char *text = malloc(n * 128), *p = text;
	struct lease_list *l;
	size_t i;

	for (i = 0; i < n; i++)
		p += snprintf(p, 128, "lease 10.%zu.%zu.%zu {\n"
		    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
		    "\tends 4 2099/01/01 00:00:00 UTC;\n}\n",
		    i >> 16, (i >> 8) & 255, i & 255);
	l = parse(text);
	CHECK(l->n == n && l->problems_total == 0);
	CHECK(l->v[n - 1].ip == (0x0a000000 | (uint32_t)(n - 1)));
	done(l);
	free(text);
}

static void
test_round_trip(void)
{
	struct lease_list *l = parse(
	    "lease 10.0.0.1 {\n"
	    "\tstarts 4 2026/01/01 00:00:00;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "\thardware ipsec-tunnel 1:2:3;\n"
	    "\tuid \"text uid\";\n"
	    "\tabandoned;\n"
	    "\tclient-hostname \" spaced \";\n"
	    "\thostname \"h\";\n"
	    "\ttimestamp 0 1970/01/04 00:00:00 UTC;\n"
	    "\tclass \"ignored\";\n"
	    "}\n"
	    "lease 10.0.0.2 {\n"
	    "\tstarts 4 2026/01/01 00:00:00 UTC;\n"
	    "\tends 4 2099/01/01 00:00:00 UTC;\n"
	    "}\n"), *r;
	char *buf = NULL;
	size_t len = 0, i;
	FILE *f = open_memstream(&buf, &len);

	CHECK(l->n == 2 && l->problems_total == 0);
	for (i = 0; i < l->n; i++)
		CHECK(lease_write(f, &l->v[i]) == 0);
	fclose(f);
	r = parse(buf);
	CHECK(r->n == l->n && r->problems_total == 0);
	for (i = 0; i < l->n && i < r->n; i++)
		CHECK(lease_equal(&l->v[i], &r->v[i]));
	done(l);
	done(r);
	free(buf);

	/* The writer's output for a dhcpd record is dhcpd's, byte for byte. */
	l = parse(dhcpd_record);
	f = open_memstream(&buf, &len);
	lease_write(f, &l->v[0]);
	fclose(f);
	CHECK_STR(buf, dhcpd_record);
	done(l);
	free(buf);
}

static void
test_vis(void)
{
	char buf[64];

	CHECK(lease_vis(buf, sizeof(buf), "ab", 2, 0) == 2);
	CHECK_STR(buf, "ab");
	CHECK(lease_vis(buf, sizeof(buf), "a b\\\x7f\xff", 6, 0) ==
	    1 + 4 + 1 + 2 + 4 + 4);
	CHECK_STR(buf, "a\\040b\\\\\\177\\377");
	CHECK(lease_vis(buf, sizeof(buf), "a b\t", 4, LEASE_VIS_SPACE) == 7);
	CHECK_STR(buf, "a b\\011");
	/* Cut only between whole sequences. */
	CHECK(lease_vis(buf, 4, "a\x01", 2, 0) == 5);
	CHECK_STR(buf, "a");
	CHECK(lease_vis(buf, 1, "abc", 3, 0) == 3);
	CHECK_STR(buf, "");
}

static void
test_hex(void)
{
	uint8_t v[3] = { 0x00, 0xab, 0x0f };
	char buf[16];

	lease_format_hex(v, 3, buf, 9);
	CHECK_STR(buf, "00:ab:0f");
	lease_format_hex(v, 3, buf, 8);
	CHECK_STR(buf, "00:ab");
	lease_format_hex(v, 0, buf, sizeof(buf));
	CHECK_STR(buf, "");
}

static char *
capture_select(const struct lease_list *l, int states, int history, int csv)
{
	const struct lease **v;
	size_t n, len;
	char *buf = NULL;
	FILE *f = open_memstream(&buf, &len);

	CHECK(report_select(l, NOW, states, history, &v, &n) == 0);
	if (csv)
		report_csv(f, v, n, NOW);
	else
		report_table(f, v, n, NOW);
	fclose(f);
	free(v);
	return buf;
}

static char *
capture_stats(const struct lease_list *l, int states)
{
	struct ip_stat *s;
	size_t n, len;
	char *buf = NULL;
	FILE *f = open_memstream(&buf, &len);

	CHECK(report_stats(l, NOW, states, &s, &n) == 0);
	report_stats_csv(f, s, n);
	fclose(f);
	free(s);
	return buf;
}

#define REC(ip, start, end, mac, extra)					\
	"lease " ip " {\n\tstarts 1 " start " UTC;\n\tends 1 " end	\
	" UTC;\n\thardware ethernet " mac ";\n" extra "}\n"

/* dhcpparser: compared addresses as strings, so 10.0.0.10 came before .2. */
static void
test_numeric_order(void)
{
	struct lease_list *l = parse(
	    REC("10.0.0.10", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:10", "")
	    REC("10.0.0.2", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:02", "")
	    REC("9.0.0.1", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:09", ""));
	char *out = capture_select(l, REPORT_ALL, 0, 1);

	CHECK_STR(out,
	    "ip,mac,state,starts,ends,uid,hostname\n"
	    "9.0.0.1,00:00:00:00:00:09,active,"
	    "2026-01-01T00:00:00Z,2099-01-01T00:00:00Z,,\n"
	    "10.0.0.2,00:00:00:00:00:02,active,"
	    "2026-01-01T00:00:00Z,2099-01-01T00:00:00Z,,\n"
	    "10.0.0.10,00:00:00:00:00:10,active,"
	    "2026-01-01T00:00:00Z,2099-01-01T00:00:00Z,,\n");
	free(out);
	done(l);
}

/*
 * dhcpparser: filtered before removing duplicates, so a lease the client had
 * released (dhcpd appends a record whose ends is the release time) still
 * showed as active from the older record.
 */
static void
test_latest_record_wins(void)
{
	struct lease_list *l = parse(
	    REC("10.0.0.5", "2025/12/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:05", "")
	    REC("10.0.0.5", "2025/12/01 00:00:00", "2025/12/02 00:00:00",
	    "00:00:00:00:00:05", ""));
	char *out;

	out = capture_select(l, REPORT_ACTIVE, 0, 1);
	CHECK_STR(out, "ip,mac,state,starts,ends,uid,hostname\n");
	free(out);
	out = capture_select(l, REPORT_EXPIRED, 0, 1);
	CHECK_STR(out, "ip,mac,state,starts,ends,uid,hostname\n"
	    "10.0.0.5,00:00:00:00:00:05,expired,"
	    "2025-12-01T00:00:00Z,2025-12-02T00:00:00Z,,\n");
	free(out);
	/* With history, both records in file order. */
	out = capture_select(l, REPORT_ALL, 1, 1);
	CHECK(strstr(out, "active") < strstr(out, "expired"));
	free(out);
	done(l);
}

/*
 * dhcpparser: with -s -N, a renewal of an address counted against whichever
 * address had been added last.
 */
static void
test_stats_per_address(void)
{
	struct lease_list *l = parse(
	    REC("10.0.0.5", "2026/01/01 00:00:00", "2026/01/02 00:00:00",
	    "00:00:00:00:00:05", "")
	    REC("10.0.0.6", "2026/01/01 00:00:00", "2026/01/03 00:00:00",
	    "00:00:00:00:00:06", "")
	    REC("10.0.0.5", "2026/01/02 00:00:00", "2026/01/02 12:00:00",
	    "00:00:00:00:00:05", "")
	    REC("10.0.0.7", "2026/01/02 00:00:00", "2026/01/01 00:00:00",
	    "00:00:00:00:00:07", ""));
	char *out = capture_stats(l, REPORT_ALL);

	CHECK_STR(out, "ip,leases,seconds\n"
	    "10.0.0.5,2,129600\n"
	    "10.0.0.6,1,172800\n"
	    "10.0.0.7,1,0\n");
	free(out);
	done(l);
}

static void
test_states(void)
{
	struct lease_list *l = parse(
	    REC("10.0.0.1", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:01", "\tabandoned;\n")
	    REC("10.0.0.2", "2025/01/01 00:00:00", "2026/01/01 00:00:00",
	    "00:00:00:00:00:02", "")
	    REC("10.0.0.3", "2025/01/01 00:00:00", "2026/01/01 00:00:01",
	    "00:00:00:00:00:03", ""));

	/* Abandoned counts as not active; ends == now has ended. */
	CHECK(report_state(&l->v[0], NOW) == LEASE_STATE_ABANDONED);
	CHECK(report_state(&l->v[1], NOW) == LEASE_STATE_EXPIRED);
	CHECK(report_state(&l->v[2], NOW) == LEASE_STATE_ACTIVE);
	{
		const struct lease **v;
		size_t n;

		CHECK(report_select(l, NOW, REPORT_EXPIRED, 0, &v, &n) == 0);
		CHECK(n == 2 && v[0]->ip == 0x0a000001 &&
		    v[1]->ip == 0x0a000002);
		free(v);
		CHECK(report_select(l, NOW, REPORT_ACTIVE, 0, &v, &n) == 0);
		CHECK(n == 1 && v[0]->ip == 0x0a000003);
		free(v);
	}
	done(l);

	l = parse("");
	{
		const struct lease **v;
		size_t n;

		CHECK(report_select(l, NOW, REPORT_ALL, 0, &v, &n) == 0);
		CHECK(n == 0 && v == NULL);
	}
	done(l);
}

static void
test_output_encoding(void)
{
	struct lease_list *l = parse(
	    REC("10.0.0.1", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:01", "\tclient-hostname \"a,b\"c\\d\";\n")
	    REC("10.0.0.2", "2026/01/01 00:00:00", "2099/01/01 00:00:00",
	    "00:00:00:00:00:02", "\tclient-hostname \"\x1b]0;x\x07\";\n"));
	char *out;

	out = capture_select(l, REPORT_ALL, 0, 1);
	CHECK_STR(out, "ip,mac,state,starts,ends,uid,hostname\n"
	    "10.0.0.1,00:00:00:00:00:01,active,"
	    "2026-01-01T00:00:00Z,2099-01-01T00:00:00Z,,\"a,b\"\"c\\\\d\"\n"
	    "10.0.0.2,00:00:00:00:00:02,active,"
	    "2026-01-01T00:00:00Z,2099-01-01T00:00:00Z,,\\033]0;x\\007\n");
	free(out);
	out = capture_select(l, REPORT_ALL, 0, 0);
	CHECK(strchr(out, '\x1b') == NULL && strchr(out, '\x07') == NULL);
	free(out);
	done(l);
}

int
main(void)
{
	test_dhcpd_record();
	test_optional_lines();
	test_dhcpd_layout_quirks();
	test_any_order_and_old_time();
	test_times();
	test_bad_headers();
	test_bad_statements();
	test_structure_problems();
	test_problem_cap();
	test_hostnames();
	test_uid_forms();
	test_many_records();
	test_round_trip();
	test_vis();
	test_hex();
	test_numeric_order();
	test_latest_record_wins();
	test_stats_per_address();
	test_states();
	test_output_encoding();
	printf("test_lease: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
