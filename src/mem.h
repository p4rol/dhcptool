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
 * mem.h: growing arrays.
 */
#ifndef MEM_H
#define MEM_H

#include <stddef.h>

/*
 * Make room for element n of the array whose address is array (a pointer
 * to a pointer of any type) and whose capacity is *cap: when n < *cap
 * nothing is done; else the array is reallocated with reallocarray(3), to
 * first elements of size bytes if it has none yet, else twice as many.
 * Returns 0, or -1 with errno set and the array as it was.
 */
int	mem_grow(void *array, size_t *cap, size_t n, size_t size,
	    size_t first);

#endif
