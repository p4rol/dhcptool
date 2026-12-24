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
 * mem.c: growing arrays, one way for all of them.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include "mem.h"

int
mem_grow(void *array, size_t *cap, size_t n, size_t size, size_t first)
{
	void *old, *nv;
	size_t ncap;

	if (n < *cap)
		return 0;
	if (*cap == 0)
		ncap = first > n ? first : n + 1;
	else if (*cap > SIZE_MAX / 2) {
		errno = ENOMEM;
		return -1;
	} else
		ncap = *cap * 2;
	if (ncap <= n) {
		if (n == SIZE_MAX) {
			errno = ENOMEM;
			return -1;
		}
		ncap = n + 1;
	}
	/* The pointer is copied, not cast: array may point to any type. */
	memcpy(&old, array, sizeof(old));
	if ((nv = reallocarray(old, ncap, size)) == NULL)
		return -1;
	memcpy(array, &nv, sizeof(nv));
	*cap = ncap;
	return 0;
}
