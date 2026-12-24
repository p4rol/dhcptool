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
 * netboot.c: give a host a boot file and a boot server in dhcpd.conf, or
 * take them away.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lease.h"
#include "netboot.h"

static int
is_blank(int ch)
{
	return ch == ' ' || ch == '\t' || ch == '\r';
}

int
netboot_check_file(const char *a, char *why, size_t size)
{
	size_t i, n = strlen(a);

	if (n == 0) {
		snprintf(why, size, "give a file name");
		return -1;
	}
	if (n > NETBOOT_FILE_MAX) {
		snprintf(why, size, "the name is longer than %d bytes, the "
		    "room a DHCP reply has for it", NETBOOT_FILE_MAX);
		return -1;
	}
	for (i = 0; i < n; i++) {
		unsigned char ch = (unsigned char)a[i];

		if (ch <= ' ' || ch >= 0x7f || ch == '"' || ch == '\\') {
			snprintf(why, size, "the name has a blank, a '\"', a "
			    "'\\' or a byte that is not printable ASCII");
			return -1;
		}
	}
	return 0;
}

int
netboot_check_server(const char *a, uint32_t *ip, char *why, size_t size)
{
	if (lease_parse_ip(a, strlen(a), ip) == -1) {
		snprintf(why, size, "give an IPv4 address, such as "
		    "192.168.10.1; dhcpd looks names up when it starts, and "
		    "does not start if it cannot");
		return -1;
	}
	if (*ip == 0 || *ip == 0xffffffffU) {
		snprintf(why, size, "%s is not the address of a server", a);
		return -1;
	}
	return 0;
}

int
netboot_default_server(const struct conf_list *c, const struct conf_host *h,
    const uint32_t *self, size_t nself, uint32_t *ip)
{
	const struct conf_subnet *s = NULL;
	size_t i, j;

	for (i = 0; i < h->naddr && s == NULL; i++) {
		if (h->addr[i].name[0] != '\0')
			continue;
		for (j = 0; j < c->nsubnet && s == NULL; j++)
			if ((h->addr[i].ip & c->subnet[j].mask) ==
			    (c->subnet[j].net & c->subnet[j].mask))
				s = &c->subnet[j];
	}
	if (s == NULL && h->in_subnet > 0)
		s = &c->subnet[h->in_subnet - 1];
	if (s == NULL)
		return -1;
	for (i = 0; i < nself; i++) {
		uint32_t net = s->net & s->mask;

		if ((self[i] & s->mask) == net && self[i] != net &&
		    self[i] != (net | ~s->mask)) {
			*ip = self[i];
			return 0;
		}
	}
	return -1;
}

static size_t
line_start(const char *buf, size_t off)
{
	while (off > 0 && buf[off - 1] != '\n')
		off--;
	return off;
}

/* Only blanks between the start of its line and off. */
static int
first_on_line(const char *buf, size_t off)
{
	size_t p;

	for (p = line_start(buf, off); p < off; p++)
		if (!is_blank((unsigned char)buf[p]))
			return 0;
	return 1;
}

/* What goes with a statement: its whole line, or it and the blanks after. */
static void
cut_of(const char *buf, size_t len, const struct conf_span *sp, size_t *s,
    size_t *e)
{
	size_t q = sp->end;

	while (q < len && is_blank((unsigned char)buf[q]))
		q++;
	if (q < len && buf[q] == '#')
		while (q < len && buf[q] != '\n')
			q++;
	if (first_on_line(buf, sp->off) && (q == len || buf[q] == '\n')) {
		*s = line_start(buf, sp->off);
		*e = q < len ? q + 1 : len;
		return;
	}
	*s = sp->off;
	*e = sp->end;
	while (*e < len && is_blank((unsigned char)buf[*e]))
		(*e)++;
}

/* The blanks before the host's statements, or one level in from "host". */
static void
inner_indent(const struct conf_host *h, char *out, size_t size)
{
	if (h->has_inner)
		snprintf(out, size, "%s", h->inner);
	else if (h->indent[0] == '\0' || strchr(h->indent, '\t') != NULL)
		snprintf(out, size, "%s\t", h->indent);
	else
		snprintf(out, size, "%s        ", h->indent);
}

char *
netboot_apply(const char *buf, size_t len, const struct conf_host *h,
    const char *file, const char *server, size_t *outlen)
{
	char add[2 * (2 * CONF_INDENT_MAX + 8) + NETBOOT_FILE_MAX +
	    CONF_NAME_MAX + 64], ind[2 * CONF_INDENT_MAX + 9], *out;
	size_t i, at, close, pos = 0, w = 0, s, e;
	int alone;

	if (h->nboot_stmt > CONF_BOOT_STMTS || h->end_off == 0 ||
	    h->end_off > len)
		return NULL;
	close = h->end_off - 1;
	alone = first_on_line(buf, close);
	at = alone ? line_start(buf, close) : close;
	add[0] = '\0';
	if (file != NULL && alone) {
		/* The line ends the file already has before the "}". */
		const char *eol = at >= 2 && buf[at - 2] == '\r' ? "\r\n" :
		    "\n";

		inner_indent(h, ind, sizeof(ind));
		snprintf(add, sizeof(add), "%snext-server %s;%s%sfilename "
		    "\"%s\";%s", ind, server, eol, ind, file, eol);
	} else if (file != NULL)
		snprintf(add, sizeof(add), "next-server %s; filename \"%s\"; ",
		    server, file);
	if ((out = malloc(len + strlen(add) + 2)) == NULL)
		return NULL;
	/* Every statement of the host ends before its "}" line or "}". */
	for (i = 0; i < h->nboot_stmt; i++) {
		cut_of(buf, len, &h->boot_stmt[i], &s, &e);
		if (s < pos || e > at) {
			free(out);
			return NULL;
		}
		memcpy(out + w, buf + pos, s - pos);
		w += s - pos;
		pos = e;
	}
	memcpy(out + w, buf + pos, at - pos);
	w += at - pos;
	if (!alone && file != NULL && w > 0 &&
	    !is_blank((unsigned char)out[w - 1]))
		out[w++] = ' ';
	memcpy(out + w, add, strlen(add));
	w += strlen(add);
	memcpy(out + w, buf + at, len - at);
	w += len - at;
	out[w] = '\0';
	*outlen = w;
	return out;
}

static int
same_boot(const struct conf_host *a, const struct conf_host *b)
{
	return a->filename_from == b->filename_from &&
	    strcmp(a->filename, b->filename) == 0 &&
	    a->next_server_from == b->next_server_from &&
	    strcmp(a->next_server, b->next_server) == 0;
}

const char *
netboot_verify(const struct conf_list *c, size_t which,
    const struct conf_list *nc, const char *file, const char *server)
{
	const struct conf_host *h;
	size_t i;

	if (nc->problems_total != 0)
		return "the new file has problems";
	if (nc->n != c->n || nc->nsubnet != c->nsubnet ||
	    nc->nboot_scope != c->nboot_scope || which >= c->n)
		return "the new file has other hosts or blocks";
	for (i = 0; i < c->n; i++) {
		if (!conf_host_equal(&c->v[i], &nc->v[i]))
			return "a host changed";
		if (i != which && !same_boot(&c->v[i], &nc->v[i]))
			return "the boot file of another host changed";
	}
	h = &nc->v[which];
	if (file == NULL) {
		if (h->filename_from == CONF_BOOT_OWN ||
		    h->next_server_from == CONF_BOOT_OWN || h->nboot_stmt != 0)
			return "the host still has a boot file of its own";
		return NULL;
	}
	if (h->filename_from != CONF_BOOT_OWN ||
	    strcmp(h->filename, file) != 0 ||
	    h->next_server_from != CONF_BOOT_OWN ||
	    strcmp(h->next_server, server) != 0 || h->nboot_stmt != 2)
		return "the host does not have the new boot file and server";
	return NULL;
}
