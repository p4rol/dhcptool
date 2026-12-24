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
 * Unit tests for dhcptool tidy: the indent unit, depths around comments,
 * strings and one-line blocks, what is reported, and the two checks made
 * before a tidied file is saved.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "tidy.h"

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

/*
 * Tidy text, check the result is safe (same lines and tokens) and stable
 * (tidying it again changes nothing), and return it; t keeps the report.
 */
static char *
tidied(const char *text, struct tidy *t)
{
	struct tidy again;
	char *out;

	if (tidy_run(text, strlen(text), t) == -1)
		exit(1);
	if ((out = malloc(t->len + 1)) == NULL)
		exit(1);
	memcpy(out, t->text, t->len);
	out[t->len] = '\0';
	CHECK(strlen(out) == t->len);
	CHECK(tidy_same_lines(text, strlen(text), out, t->len));
	CHECK(conf_same_tokens(text, strlen(text), out, t->len));
	if (tidy_run(out, t->len, &again) == -1)
		exit(1);
	CHECK(again.nlines == 0 && again.len == t->len &&
	    memcmp(again.text, out, t->len) == 0);
	tidy_free(&again);
	return out;
}

/* The file from the request, with the closing "}" it was cut before. */
static void
test_mixed_spaces(void)
{
	static const char in[] =
	    "# Log file for this process is /var/log/messages\n"
	    "# DEBUG: If the dhcpd process fails "
	    "to start/restart, run dhcpd -d\n"
	    "# to run without daemonizing and see why it's not happy\n"
	    "\n"
	    "# HOME\n"
	    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
	    "\n"
	    "        range 192.168.10.100 192.168.10.200;\n"
	    "        default-lease-time 600;\n"
	    "        max-lease-time 6000;\n"
	    "\n"
	    "                option routers 192.168.10.1;\n"
	    "                option domain-name-servers 192.168.10.9;\n"
	    "                option ntp-servers 192.168.10.1;\n"
	    "\n"
	    "\n"
	    "        host pi {\n"
	    "                hardware ethernet 00:00:5e:00:53:06;\n"
	    "                fixed-address 192.168.10.2;\n"
	    "                option host-name \"pi\";\n"
	    "        }\n"
	    "        host pi-zero {\n"
	    "                                "
	    "hardware ethernet 00:00:5e:00:53:07;\n"
	    "                                fixed-address 192.168.10.3;\n"
	    "                                option host-name \"pi-zero\";\n"
	    "                }\n"
	    "}\n";
	struct tidy t;
	char *out = tidied(in, &t);

	CHECK_STR(t.unit_desc, "8 spaces");
	CHECK_STR(out,
	    "# Log file for this process is /var/log/messages\n"
	    "# DEBUG: If the dhcpd process fails "
	    "to start/restart, run dhcpd -d\n"
	    "# to run without daemonizing and see why it's not happy\n"
	    "\n"
	    "# HOME\n"
	    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
	    "\n"
	    "        range 192.168.10.100 192.168.10.200;\n"
	    "        default-lease-time 600;\n"
	    "        max-lease-time 6000;\n"
	    "\n"
	    "        option routers 192.168.10.1;\n"
	    "        option domain-name-servers 192.168.10.9;\n"
	    "        option ntp-servers 192.168.10.1;\n"
	    "\n"
	    "\n"
	    "        host pi {\n"
	    "                hardware ethernet 00:00:5e:00:53:06;\n"
	    "                fixed-address 192.168.10.2;\n"
	    "                option host-name \"pi\";\n"
	    "        }\n"
	    "        host pi-zero {\n"
	    "                hardware ethernet 00:00:5e:00:53:07;\n"
	    "                fixed-address 192.168.10.3;\n"
	    "                option host-name \"pi-zero\";\n"
	    "        }\n"
	    "}\n");
	CHECK(t.nlines == 7 && t.nchange == 3);
	if (t.nchange == 3) {
		CHECK(t.change[0].first == 12 && t.change[0].last == 14);
		CHECK_STR(t.change[0].what, "indented 16 spaces, now 8 spaces");
		CHECK(t.change[1].first == 23 && t.change[1].last == 25);
		CHECK_STR(t.change[1].what,
		    "indented 32 spaces, now 16 spaces");
		CHECK(t.change[2].first == 26 && t.change[2].last == 26);
		CHECK_STR(t.change[2].what, "indented 16 spaces, now 8 spaces");
	}
	free(out);
	tidy_free(&t);
}

static void
test_tabs(void)
{
	struct tidy t;
	char *out;

	/* Mostly tabs: tabs; a line of spaces is turned into tabs. */
	out = tidied(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.200;\n"
	    "    option routers 10.0.0.1;\n"
	    "\thost a {\n"
	    "\t\t\thardware ethernet 0:0:0:0:0:1;\t \n"
	    "\t}\n"
	    "}\n", &t);
	CHECK_STR(t.unit_desc, "a tab");
	CHECK_STR(out,
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.200;\n"
	    "\toption routers 10.0.0.1;\n"
	    "\thost a {\n"
	    "\t\thardware ethernet 0:0:0:0:0:1;\n"
	    "\t}\n"
	    "}\n");
	CHECK(t.nchange == 2);
	if (t.nchange == 2) {
		CHECK_STR(t.change[0].what, "indented 4 spaces, now 1 tab");
		CHECK_STR(t.change[1].what, "indented 3 tabs, now 2 tabs; "
		    "blanks at the end removed");
	}
	free(out);
	tidy_free(&t);

	/* Nothing indented at all: a tab. */
	out = tidied("subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "range 10.0.0.100 10.0.0.200;\n}\n", &t);
	CHECK_STR(t.unit_desc, "a tab");
	CHECK_STR(out, "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\trange 10.0.0.100 10.0.0.200;\n}\n");
	free(out);
	tidy_free(&t);
}

static void
test_braces_in_text(void)
{
	struct tidy t;
	char *out;

	/* Braces in strings and comments, and blocks on one line. */
	out = tidied(
	    "option domain-name \"a{b\";  # {\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.9; }\n"
	    "group {\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; } # }\n"
	    "host b {\n"
	    "option host-name \"}\";\n"
	    "} }\n"
	    "# the end\n", &t);
	CHECK_STR(out,
	    "option domain-name \"a{b\";  # {\n"
	    "subnet 10.0.0.0 netmask 255.255.255.0 { range 10.0.0.9; }\n"
	    "group {\n"
	    "\thost a { hardware ethernet 0:0:0:0:0:1; } # }\n"
	    "\thost b {\n"
	    "\t\toption host-name \"}\";\n"
	    "} }\n"
	    "# the end\n");
	free(out);
	tidy_free(&t);

	/* dhcpd ends a string at '"' even after a backslash. */
	out = tidied("group {\noption x \"a\\\";\nhost a { }\n}\n", &t);
	CHECK_STR(out, "group {\n\toption x \"a\\\";\n\thost a { }\n}\n");
	free(out);
	tidy_free(&t);
}

static void
test_strings_over_lines(void)
{
	struct tidy t;
	char *out;

	/*
	 * A string over two lines: inside it nothing changes, not even the
	 * blanks before its line break.  The unit is 6 spaces, as both lines
	 * one level deep have it.
	 */
	out = tidied(
	    "group {\n"
	    "      option domain-name \"two   \n"
	    "   lines\";\n"
	    "      option x 1;   \n"
	    "        option y 2;\n"
	    "}\n", &t);
	CHECK_STR(t.unit_desc, "6 spaces");
	CHECK_STR(out,
	    "group {\n"
	    "      option domain-name \"two   \n"
	    "   lines\";\n"
	    "      option x 1;\n"
	    "      option y 2;\n"
	    "}\n");
	CHECK(t.nchange == 2);
	free(out);
	tidy_free(&t);
}

static void
test_line_ends(void)
{
	struct tidy t;
	char *out;

	/* "\r\n" stays; blanks before "\r" go; no "\n" at the end stays so. */
	out = tidied("subnet 10.0.0.0 netmask 255.255.255.0 {\r\n"
	    "    range 10.0.0.9;  \r\n"
	    "  \r\n"
	    "}", &t);
	CHECK_STR(out, "subnet 10.0.0.0 netmask 255.255.255.0 {\r\n"
	    "    range 10.0.0.9;\r\n"
	    "\r\n"
	    "}");
	CHECK(t.nchange == 2);
	if (t.nchange == 2) {
		CHECK_STR(t.change[0].what, "blanks at the end removed");
		CHECK_STR(t.change[1].what, "blanks on an empty line removed");
	}
	free(out);
	tidy_free(&t);

	out = tidied("", &t);
	CHECK(t.len == 0 && t.nlines == 0);
	free(out);
	tidy_free(&t);

	out = tidied("\n\n# only comments\n", &t);
	CHECK_STR(out, "\n\n# only comments\n");
	CHECK(t.nlines == 0);
	free(out);
	tidy_free(&t);
}

static void
test_checks(void)
{
	static const char a[] = "group {\n  option x \"a  b\";\n}\n";

	CHECK(tidy_same_lines(a, strlen(a),
	    "group {\n\toption x \"a  b\";\n}\n", strlen(a) - 1));
	CHECK(!tidy_same_lines(a, strlen(a),
	    "group {\n\toption x \"a b\";\n}\n", strlen(a) - 2));
	CHECK(!tidy_same_lines(a, strlen(a), "group {\n\n\toption x \"a  b\";\n"
	    "}\n", strlen(a)));
	CHECK(!tidy_same_lines(a, strlen(a), "group {\n", 8));

	CHECK(conf_same_tokens(a, strlen(a), "group{option x \"a  b\" ;}", 24));
	/* Inside a string, blanks count. */
	CHECK(!conf_same_tokens(a, strlen(a), "group{option x \"a b\";}", 22));
	CHECK(!conf_same_tokens(a, strlen(a), "group{option y \"a  b\";}", 23));
	CHECK(!conf_same_tokens(a, strlen(a), "group{option x \"a  b\";", 22));
	/* Comments are not tokens. */
	CHECK(conf_same_tokens("a; # x\n", 7, "a; # y\n", 7));
}

int
main(void)
{
	test_mixed_spaces();
	test_tabs();
	test_braces_in_text();
	test_strings_over_lines();
	test_line_ends();
	test_checks();
	printf("test_tidy: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
