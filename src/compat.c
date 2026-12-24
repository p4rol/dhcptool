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
 * compat.c: reallocarray(3) and strtonum(3) where the system has none, as
 * OpenBSD documents them.  Empty on OpenBSD.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

#include "compat.h"

void *
compat_reallocarray(void *p, size_t n, size_t size)
{
	if (size != 0 && n > SIZE_MAX / size) {
		errno = ENOMEM;
		return NULL;
	}
	return realloc(p, n * size);
}

long long
compat_strtonum(const char *s, long long min, long long max,
    const char **errstr)
{
	const char *why = NULL;
	long long v = 0;
	char *end;
	int e = errno;

	errno = 0;
	if (min > max)
		why = "invalid";
	else {
		v = strtoll(s, &end, 10);
		if (end == s || *end != '\0')
			why = "invalid";
		else if ((v == LLONG_MIN && errno == ERANGE) || v < min)
			why = "too small";
		else if ((v == LLONG_MAX && errno == ERANGE) || v > max)
			why = "too large";
	}
	if (errstr != NULL)
		*errstr = why;
	if (why != NULL) {
		errno = why[0] == 'i' ? EINVAL : ERANGE;
		return 0;
	}
	errno = e;
	return v;
}
#else
/* ISO C wants something in every file. */
typedef int compat_unused;
#endif
