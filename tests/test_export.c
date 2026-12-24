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
 * Unit tests for dhcptool export: which hosts become hosts(5) lines, under
 * which name, and the notes for those left out.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "export.h"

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

/* The export of text, and its notes as "LINE: MSG\n" lines. */
static void
run(const char *text, char **out, char **notes_out)
{
	struct conf_list *c = calloc(1, sizeof(*c));
	struct export_notes notes;
	char *buf = NULL, *nbuf = NULL;
	size_t len = 0, nlen = 0, i;
	FILE *f, *nf;

	memset(&notes, 0, sizeof(notes));
	if (c == NULL || conf_parse(text, strlen(text), c) == -1 ||
	    (f = open_memstream(&buf, &len)) == NULL ||
	    (nf = open_memstream(&nbuf, &nlen)) == NULL) {
		perror("setup");
		exit(1);
	}
	CHECK(c->problems_total == 0);
	CHECK(export_hosts(f, c, &notes) == 0);
	for (i = 0; i < notes.n; i++)
		fprintf(nf, "%zu: %s\n", notes.v[i].line, notes.v[i].msg);
	fclose(f);
	fclose(nf);
	export_notes_free(&notes);
	conf_list_free(c);
	free(c);
	*out = buf;
	*notes_out = nbuf;
}

static void
test_typical(void)
{
	char *out, *notes;

	run("option domain-name \"home.arpa\";\n"
	    "subnet 192.168.10.0 netmask 255.255.255.0 {\n"
	    "  range 192.168.10.100 192.168.10.200;\n"
	    "  host pi {\n"
	    "    hardware ethernet 00:00:5e:00:53:06;\n"
	    "    fixed-address 192.168.10.2;\n"
	    "    option host-name \"pi\";\n"
	    "  }\n"
	    "  host srv { fixed-address 192.168.10.4; "
	    "option host-name \"srv\"; }\n"
	    "}\n", &out, &notes);
	CHECK_STR(out, "192.168.10.2\tpi\n192.168.10.4\tsrv\n");
	CHECK_STR(notes, "");
	free(out);
	free(notes);
}

static void
test_names(void)
{
	char *out, *notes;

	/* The host-name, not the block's name; inherited and declared too. */
	run("host block-name { fixed-address 10.0.0.1; "
	    "option host-name \"given\"; }\n"
	    "group { option host-name \"shared\"; "
	    "host x { fixed-address 10.0.0.2; } }\n"
	    "group { use-host-decl-names on; "
	    "host decl { fixed-address 10.0.0.3; } }\n"
	    "host fqdn { fixed-address 10.0.0.4; "
	    "option host-name \"nas.home.arpa\"; }\n", &out, &notes);
	CHECK_STR(out, "10.0.0.1\tgiven\n10.0.0.2\tshared\n10.0.0.3\tdecl\n"
	    "10.0.0.4\tnas.home.arpa\n");
	CHECK_STR(notes, "");
	free(out);
	free(notes);
}

static void
test_left_out(void)
{
	char *out, *notes;

	run("host dynamic { hardware ethernet 00:00:00:00:00:01; "
	    "option host-name \"d\"; }\n"				/* 1 */
	    "host unnamed { fixed-address 10.0.0.1; }\n"
	    "host hexname { fixed-address 10.0.0.2; "
	    "option host-name 70:69; }\n"
	    "host blank { fixed-address 10.0.0.3; "
	    "option host-name \"a b\"; }\n"
	    "host mixed { fixed-address printer.home.arpa, 10.0.0.5; "
	    "option host-name \"printer\"; }\n", &out, &notes);	/* 5 */
	CHECK_STR(out, "10.0.0.5\tprinter\n");
	CHECK_STR(notes,
	    "1: host dynamic not exported: it has no fixed-address\n"
	    "2: host unnamed not exported: it is given no name (no option "
	    "host-name, and use-host-decl-names is not on)\n"
	    "3: host hexname not exported: its host-name is given as hex "
	    "bytes\n"
	    "4: host blank not exported: its host-name has blanks, \"#\" or "
	    "bytes that are not printable ASCII\n"
	    "5: host mixed: fixed-address "
	    "printer.home.arpa not exported: it is "
	    "a name, not an address\n");
	free(out);
	free(notes);
}

static void
test_repeats(void)
{
	char *out, *notes;

	/*
	 * A chain of hosts for one machine with the same address writes it
	 * once; the same name at two addresses, or two names at one address,
	 * are written as they are, for the reader to judge.
	 */
	run("host a1 { hardware ethernet 00:00:00:00:00:01; "
	    "fixed-address 10.0.0.1; option host-name \"a\"; }\n"
	    "host a2 { hardware ethernet 00:00:00:00:00:01; "
	    "fixed-address 10.0.0.1, 10.1.0.1; option host-name \"a\"; }\n"
	    "host b { fixed-address 10.0.0.1; option host-name \"b\"; }\n"
	    "host many { fixed-address 10.0.0.9, 10.0.0.8, 10.0.0.9; "
	    "option host-name \"m\"; }\n", &out, &notes);
	CHECK_STR(out, "10.0.0.1\ta\n10.1.0.1\ta\n10.0.0.1\tb\n"
	    "10.0.0.9\tm\n10.0.0.8\tm\n");
	CHECK_STR(notes, "");
	free(out);
	free(notes);
}

static void
test_empty(void)
{
	char *out, *notes;

	run("", &out, &notes);
	CHECK_STR(out, "");
	CHECK_STR(notes, "");
	free(out);
	free(notes);
	run("# only a comment\noption domain-name \"x\";\n", &out, &notes);
	CHECK_STR(out, "");
	CHECK_STR(notes, "");
	free(out);
	free(notes);
}

int
main(void)
{
	test_typical();
	test_names();
	test_left_out();
	test_repeats();
	test_empty();
	printf("test_export: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
