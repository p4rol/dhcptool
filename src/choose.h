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
 * choose.h: choose a host of dhcpd.conf, as remove and netboot do.
 */
#ifndef CHOOSE_H
#define CHOOSE_H

#include "conf.h"

/*
 * The host given, by name, MAC address or fixed address; with given NULL,
 * the host chosen from a numbered list of all of them.  An answer that
 * matches nothing is asked for again, and when several hosts match, the
 * question is which of them.  At the end of the input, "Stopped" and exit.
 */
const struct conf_host *choose_host(const struct conf_list *c,
	    const char *given);

/* "  Not accepted: why." */
void	choose_refused(const char *why);

#endif
