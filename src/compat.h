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
 * compat.h: the OpenBSD functions dhcptool uses that other systems may
 * lack, for the tests and fuzzing done elsewhere.  On OpenBSD the system's
 * own are used and compat.c is empty.  Include it after the system headers.
 */
#ifndef COMPAT_H
#define COMPAT_H

#ifndef __OpenBSD__
#include <stddef.h>

#define reallocarray	compat_reallocarray
#define strtonum	compat_strtonum

void		*compat_reallocarray(void *, size_t, size_t);
long long	 compat_strtonum(const char *, long long, long long,
		    const char **);
#endif

#endif
