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
 * Unit tests for mem_grow() and for the OpenBSD functions compat.c gives
 * other systems: here the system's own on OpenBSD, compat.c's elsewhere.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include "mem.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

struct item {
	char	s[16];
};

/* Room is made at n == cap, first to "first", then twice as much. */
static void
test_grow(void)
{
	struct item *v = NULL, *was;
	size_t cap = 0, n;

	CHECK(mem_grow(&v, &cap, 0, sizeof(*v), 4) == 0);
	CHECK(v != NULL && cap == 4);
	for (n = 0; n < 100; n++) {
		CHECK(mem_grow(&v, &cap, n, sizeof(*v), 4) == 0);
		snprintf(v[n].s, sizeof(v[n].s), "%zu", n);
	}
	CHECK(cap == 128);
	CHECK(strcmp(v[0].s, "0") == 0 && strcmp(v[99].s, "99") == 0);
	was = v;
	CHECK(mem_grow(&v, &cap, 5, sizeof(*v), 4) == 0);
	CHECK(v == was && cap == 128);
	free(v);
}

/*
 * A size that does not fit in a size_t is refused, and the array is left
 * as it was.  realloc(p, n * size) would wrap and give a small array.
 */
static void
test_too_large(void)
{
	struct item *v = NULL;
	size_t cap = 0;

	errno = 0;
	CHECK(mem_grow(&v, &cap, 0, sizeof(*v),
	    SIZE_MAX / sizeof(*v) + 2) == -1);
	CHECK(errno == ENOMEM && v == NULL && cap == 0);

	CHECK(mem_grow(&v, &cap, 0, sizeof(*v), 1) == 0);
	cap = SIZE_MAX / 2 + 1;		/* as if it held that many */
	errno = 0;
	CHECK(mem_grow(&v, &cap, cap, sizeof(*v), 1) == -1);
	CHECK(errno == ENOMEM && v != NULL && cap == SIZE_MAX / 2 + 1);
	free(v);

	errno = 0;
	CHECK(reallocarray(NULL, SIZE_MAX / 16 + 1, 16) == NULL);
	CHECK(errno == ENOMEM);
}

static void
test_strtonum(void)
{
	const char *why;

	CHECK(strtonum("12", 1, 20, &why) == 12 && why == NULL);
	CHECK(strtonum("0", 1, 20, &why) == 0 && why != NULL &&
	    strcmp(why, "too small") == 0);
	CHECK(strtonum("21", 1, 20, &why) == 0 &&
	    strcmp(why, "too large") == 0);
	CHECK(strtonum("99999999999999999999", 1, 20, &why) == 0 &&
	    strcmp(why, "too large") == 0);
	CHECK(strtonum("-1", 1, 20, &why) == 0 &&
	    strcmp(why, "too small") == 0);
	CHECK(strtonum("2x", 1, 20, &why) == 0 && strcmp(why, "invalid") == 0);
	CHECK(strtonum("", 1, 20, &why) == 0 && strcmp(why, "invalid") == 0);
}

int
main(void)
{
	test_grow();
	test_too_large();
	test_strtonum();
	printf("test_mem: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
