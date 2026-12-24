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
 * dhcptool.h: what the commands share.
 */
#ifndef DHCPTOOL_H
#define DHCPTOOL_H

#include <stddef.h>
#include <stdio.h>

#include "conf.h"
#include "lease.h"

#define DHCPTOOL_VERSION	"0.10.1"
#define MAX_FILE_SIZE		((size_t)256 * 1024 * 1024)

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

typedef void usage_fn(FILE *);

_Noreturn void	die(const char *, ...) PRINTF_LIKE(1, 2);
_Noreturn void	die_usage(usage_fn *, const char *, ...) PRINTF_LIKE(2, 3);

/* Open a file for reading, or exit with a message. */
FILE	*open_file(const char *name);

/* After the last file is open: pledge("stdio") on OpenBSD. */
void	 drop_rpath(void);

/* Read all of f, at most MAX_FILE_SIZE bytes, or exit with a message. */
char	*read_all(FILE *f, const char *name, size_t *len);

/* One line per problem on standard error, then a count of the rest. */
void	 print_problems(const char *name, const struct lease_problem *p,
	    size_t n, size_t total);

/*
 * Read and parse an open file, then close it; exit with a message if that
 * fails.  Free the result with conf_list_free() or lease_list_free(), then
 * free().
 */
struct conf_list	*load_conf(FILE *f, const char *name);
struct lease_list	*load_leases(FILE *f, const char *name);

/*
 * One answer from standard input, blanks trimmed; def if it is empty.
 * Returns NULL at the end of the input.  Answers that do not come from a
 * terminal are shown after the question, as a terminal would show them.
 */
char	*ask(const char *question, const char *def);
/* A question answered y or yes; anything else, or no answer, is no. */
int	 ask_yes(const char *question);
/* "Stopped: nothing was changed." and exit 1. */
_Noreturn void	stopped(void);

/* A command's -t style option: an integer from min to max, or exit. */
int	number_arg(usage_fn *u, int opt, const char *arg, int min, int max);

/* An answer that is a number from 1 to n, or 0 for any other answer. */
size_t	answer_number(const char *a, size_t n);

void	usage_add(FILE *);
int	cmd_add(int, char *[]);
void	usage_check(FILE *);
int	cmd_check(int, char *[]);
void	usage_export(FILE *);
int	cmd_export(int, char *[]);
void	usage_remove(FILE *);
int	cmd_remove(int, char *[]);
void	usage_subnets(FILE *);
int	cmd_subnets(int, char *[]);
void	usage_tidy(FILE *);
int	cmd_tidy(int, char *[]);
void	usage_hosts(FILE *);
int	cmd_hosts(int, char *[]);
void	usage_leases(FILE *);
int	cmd_leases(int, char *[]);
void	usage_netboot(FILE *);
int	cmd_netboot(int, char *[]);

#endif
