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
 * Unit tests for dhcptool remove: finding hosts, and what goes with a
 * host block: comment lines above it, a comment after it, a doubled blank
 * line; and that nothing else changes.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "remove.h"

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

static void
done(struct conf_list *c)
{
	conf_list_free(c);
	free(c);
}

/*
 * Remove the host called name from text; the result must read without
 * problems, with every other host unchanged and in order.
 */
static char *
removed(const char *text, const char *name, struct remove_span *sp)
{
	struct conf_list *c = conf(text), *r;
	const struct conf_host *h = NULL;
	char *out;
	size_t i, k = 0, len;

	for (i = 0; i < c->n; i++)
		if (strcmp(c->v[i].name, name) == 0)
			h = &c->v[i];
	if (h == NULL) {
		fprintf(stderr, "no host %s\n", name);
		exit(1);
	}
	remove_span(text, strlen(text), h, sp);
	if ((out = remove_apply(text, strlen(text), sp, &len)) == NULL)
		exit(1);
	CHECK(strlen(out) == len);
	r = conf(out);
	CHECK(r->n + 1 == c->n && r->nsubnet == c->nsubnet);
	for (i = 0; i < c->n && r->n + 1 == c->n; i++)
		if (&c->v[i] != h)
			CHECK(conf_host_equal(&c->v[i], &r->v[k++]));
	done(r);
	done(c);
	return out;
}

static void
test_match(void)
{
	struct conf_list *c = conf(
	    "subnet 10.0.0.0 netmask 255.255.255.0 { }\n"
	    "subnet 10.0.1.0 netmask 255.255.255.0 { }\n"
	    "host Printer { hardware ethernet 00:1a:2b:3c:4d:5e; "
	    "fixed-address 10.0.0.5; }\n"
	    "host printer-wifi { hardware ethernet 00:1a:2b:3c:4d:5e; "
	    "fixed-address 10.0.1.5; }\n"
	    "host nas { fixed-address 10.0.0.6, nas.home.arpa; }\n");
	const struct conf_host *v[4];

	CHECK(remove_match(c, "printer", v, 4) == 1 && v[0] == &c->v[0]);
	CHECK(remove_match(c, "PRINTER-WIFI", v, 4) == 1 && v[0] == &c->v[1]);
	/* Hosts that share a MAC address both match. */
	CHECK(remove_match(c, "00-1A-2B-3C-4D-5E", v, 4) == 2 &&
	    v[0] == &c->v[0] && v[1] == &c->v[1]);
	CHECK(remove_match(c, "10.0.1.5", v, 4) == 1 && v[0] == &c->v[1]);
	CHECK(remove_match(c, "10.0.0.6", v, 4) == 1 && v[0] == &c->v[2]);
	CHECK(remove_match(c, "10.0.0.7", v, 4) == 0);
	CHECK(remove_match(c, "nas.home.arpa", v, 4) == 0);
	CHECK(remove_match(c, "scanner", v, 4) == 0);
	CHECK(remove_match(c, "", v, 4) == 0);
	/* More matches than room: the count is still right. */
	CHECK(remove_match(c, "00:1a:2b:3c:4d:5e", v, 1) == 2);
	done(c);
}

static void
test_whole_lines(void)
{
	struct remove_span sp;
	char *out;

	/* Comment lines above go, and one of two blank lines. */
	out = removed(
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"	/* 1 */
	    "\thost a { hardware ethernet 0:0:0:0:0:1; }\n"
	    "\n"
	    "\t# The printer, in the office.\n"
	    "\t# Bought 2024.\n"				/* 5 */
	    "\thost p {\n"
	    "\t\thardware ethernet 0:0:0:0:0:2;\n"
	    "\t} # was p2\n"
	    "\n"
	    "\thost b { hardware ethernet 0:0:0:0:0:3; }\n"	/* 10 */
	    "}\n", "p", &sp);
	CHECK(sp.first_line == 4 && sp.last_line == 9 && sp.comment_lines == 2);
	CHECK_STR(out,
	    "subnet 10.0.0.0 netmask 255.255.255.0 {\n"
	    "\thost a { hardware ethernet 0:0:0:0:0:1; }\n"
	    "\n"
	    "\thost b { hardware ethernet 0:0:0:0:0:3; }\n"
	    "}\n");
	free(out);

	/* A comment after a blank line belongs to something else: it stays. */
	out = removed(
	    "# hosts\n"
	    "\n"
	    "host a { hardware ethernet 0:0:0:0:0:1; }\n"
	    "host b { hardware ethernet 0:0:0:0:0:2; }\n", "a", &sp);
	CHECK(sp.first_line == 3 && sp.last_line == 3 && sp.comment_lines == 0);
	CHECK_STR(out,
	    "# hosts\n\nhost b { hardware ethernet 0:0:0:0:0:2; }\n");
	free(out);

	/* The last line of a file without a line end. */
	out = removed("host a { }\n# old\nhost b { }", "b", &sp);
	CHECK(sp.comment_lines == 1);
	CHECK_STR(out, "host a { }\n");
	free(out);

	/* A "#" line inside a string over two lines is not a comment. */
	out = removed("option x \"a\n# b\";\nhost a { }\nhost b { }\n", "a",
	    &sp);
	CHECK(sp.comment_lines == 0);
	CHECK_STR(out, "option x \"a\n# b\";\nhost b { }\n");
	free(out);
}

static void
test_part_of_a_line(void)
{
	struct remove_span sp;
	char *out;

	/* Something after the block on its line: the block and blanks go. */
	out = removed("subnet 10.0.0.0 netmask 255.255.255.0 { host a { "
	    "hardware ethernet 0:0:0:0:0:1; }  host b { } }\n", "a", &sp);
	CHECK(sp.first_line == 1 && sp.last_line == 1);
	CHECK_STR(out,
	    "subnet 10.0.0.0 netmask 255.255.255.0 { host b { } }\n");
	free(out);

	/* Something before it: from the blanks before it to the line end. */
	out = removed("subnet 10.0.0.0 netmask 255.255.255.0 {  host a {\n"
	    "\thardware ethernet 0:0:0:0:0:1;\n} # gone\n}\n", "a", &sp);
	CHECK(sp.first_line == 1 && sp.last_line == 3);
	CHECK_STR(out, "subnet 10.0.0.0 netmask 255.255.255.0 {\n}\n");
	free(out);
}

int
main(void)
{
	test_match();
	test_whole_lines();
	test_part_of_a_line();
	printf("test_remove: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
