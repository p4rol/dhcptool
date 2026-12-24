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
 * save.c: replace dhcpd.conf safely, for the commands that change it.
 */
#ifndef __OpenBSD__
#define _XOPEN_SOURCE 700
#endif

#include <sys/stat.h>
#include <sys/wait.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dhcptool.h"
#include "save.h"

/* The longest names save_replace() makes from the file's. */
#define TEMP_NAME	"/.dhcptool.XXXXXXXXXX"
#define BACKUP_LONGEST	".YYYY-MM-DD-HHMMSS-9.bak"

/*
 * Signals that would stop dhcptool half-way through changing the file are
 * held while it changes it, and act once the file is whole again.
 */
static sigset_t	 unheld;
static int	 holding;

static void
hold_signals(void)
{
	sigset_t s;

	sigemptyset(&s);
	sigaddset(&s, SIGHUP);
	sigaddset(&s, SIGINT);
	sigaddset(&s, SIGTERM);
	if (sigprocmask(SIG_BLOCK, &s, &unheld) == 0)
		holding = 1;
}

static void
release_signals(void)
{
	if (holding) {
		holding = 0;
		sigprocmask(SIG_SETMASK, &unheld, NULL);
	}
}

/* snprintf(), or -1 with ENAMETOOLONG when the name does not fit. */
static int name_fits(char *, size_t, const char *, ...)
    PRINTF_LIKE(3, 4);

static int
name_fits(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= size) {
		errno = ENAMETOOLONG;
		return -1;
	}
	return 0;
}

static int
write_all(int fd, const char *buf, size_t len)
{
	while (len > 0) {
		ssize_t w = write(fd, buf, len);

		if (w == -1) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		buf += w;
		len -= (size_t)w;
	}
	return 0;
}

static int
dir_of(const char *path, char *dir, size_t size)
{
	const char *slash = strrchr(path, '/');

	if (slash == NULL)
		return name_fits(dir, size, ".");
	if (slash == path)
		return name_fits(dir, size, "/");
	return name_fits(dir, size, "%.*s", (int)(slash - path), path);
}

/* A new file in dir holding buf, with st's mode and owner. */
static int
write_temp(const char *dir, const char *buf, size_t len,
    const struct stat *st, char *path, size_t size)
{
	int fd;

	if (name_fits(path, size, "%s" TEMP_NAME, dir) == -1 ||
	    (fd = mkstemp(path)) == -1)
		return -1;
	if (write_all(fd, buf, len) == -1 ||
	    fchmod(fd, st->st_mode & 07777) == -1 ||
	    (fchown(fd, st->st_uid, st->st_gid) == -1 && geteuid() == 0) ||
	    fsync(fd) == -1) {
		int e = errno;

		close(fd);
		unlink(path);
		errno = e;
		return -1;
	}
	return close(fd);
}

/* The previous version, as FILE.YYYY-MM-DD-HHMMSS.bak, never replaced. */
static int
write_backup(const char *file, const char *buf, size_t len,
    const struct stat *st, char *path, size_t size)
{
	char stamp[32];
	struct tm tm;
	time_t now = time(NULL);
	int fd = -1, i, n;

	localtime_r(&now, &tm);
	strftime(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", &tm);
	for (i = 1; i <= 9 && fd == -1; i++) {
		if (i == 1)
			n = name_fits(path, size, "%s.%s.bak", file, stamp);
		else
			n = name_fits(path, size, "%s.%s-%d.bak", file, stamp,
			    i);
		if (n == -1)
			return -1;
		fd = open(path, O_WRONLY | O_CREAT | O_EXCL,
		    st->st_mode & 0777);
		if (fd == -1 && errno != EEXIST)
			return -1;
	}
	if (fd == -1)
		return -1;
	if (write_all(fd, buf, len) == -1 ||
	    (fchown(fd, st->st_uid, st->st_gid) == -1 && geteuid() == 0) ||
	    fsync(fd) == -1) {
		int e = errno;

		close(fd);
		unlink(path);
		errno = e;
		return -1;
	}
	return close(fd);
}

static void
sync_dir(const char *dir)
{
	int fd;

	if ((fd = open(dir, O_RDONLY)) != -1) {
		fsync(fd);
		close(fd);
	}
}

int
save_run(const char *path, char *const argv[])
{
	pid_t pid;
	int status;

	fflush(stdout);
	fflush(stderr);
	if ((pid = fork()) == -1)
		return -1;
	if (pid == 0) {
		/* The program may be stopped even while dhcptool holds on. */
		release_signals();
		execv(path, argv);
		fprintf(stderr, "dhcptool: %s: %s\n", path, strerror(errno));
		_exit(127);
	}
	while (waitpid(pid, &status, 0) == -1)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int
is_default_conf(const char *file)
{
	char a[PATH_MAX], b[PATH_MAX];

	return realpath(file, a) != NULL && realpath(SAVE_CONF, b) != NULL &&
	    strcmp(a, b) == 0;
}

void
save_open(struct save *sv, const char *file, const char *cmd,
    const char *leases, FILE **lf)
{
	char name[PATH_MAX];
	FILE *f;

	memset(sv, 0, sizeof(*sv));
	sv->file = file;
	/* Find out now, not after the questions, if the file can change. */
	if (dir_of(file, sv->dir, sizeof(sv->dir)) == -1 ||
	    name_fits(name, sizeof(name), "%s" TEMP_NAME, sv->dir) == -1 ||
	    name_fits(name, sizeof(name), "%s" BACKUP_LONGEST, file) == -1)
		die("%s: the path is too long to keep a backup next to it; "
		    "nothing was changed", file);
	if (access(file, W_OK) == -1 || access(sv->dir, W_OK) == -1)
		die("cannot change %s: %s; run dhcptool %s as root, with doas",
		    file, strerror(errno), cmd);
	sv->is_default = is_default_conf(file);
	/* After unveil, access(2) refuses even what execv(2) may run. */
	sv->have_dhcpd = access(SAVE_DHCPD, X_OK) == 0;
	tzset();
	f = open_file(file);
	if (leases != NULL)
		*lf = open_file(leases);
	if (fstat(fileno(f), &sv->st) == -1)
		die("%s: %s", file, strerror(errno));
#ifdef __OpenBSD__
	if (unveil(sv->dir, "rwc") == -1 ||
	    (leases != NULL && unveil(leases, "r") == -1) ||
	    unveil(SAVE_DHCPD, "x") == -1 || unveil(SAVE_RCCTL, "x") == -1 ||
	    unveil(NULL, NULL) == -1)
		die("unveil: %s", strerror(errno));
	if (pledge("stdio rpath wpath cpath fattr chown proc exec", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
	sv->text = read_all(f, file, &sv->len);
	fclose(f);
}

void
save_replace(struct save *sv, const char *text, size_t len, int no_test)
{
	char tmp[PATH_MAX], *again;
	size_t alen;
	FILE *f;

	/* From here, the file is whole when dhcptool stops. */
	hold_signals();

	/* Test the new file with dhcpd itself, next to the old one. */
	if (write_temp(sv->dir, text, len, &sv->st, tmp, sizeof(tmp)) == -1)
		die("%s: %s", sv->dir, strerror(errno));
	if (!no_test) {
		char *const test[] = { "dhcpd", "-n", "-c", tmp, NULL };

		/* If dhcpd is here, only its "yes" lets the file in. */
		if (!sv->have_dhcpd)
			printf("%s is not here, so the new file is not tested "
			    "with dhcpd -n.\n", SAVE_DHCPD);
		else if (save_run(SAVE_DHCPD, test) != 0) {
			unlink(tmp);
			die("dhcpd -n refused the new file, or could not be "
			    "run: nothing was changed");
		}
	}

	/* Nobody may have changed the file while the questions were asked. */
	f = open_file(sv->file);
	again = read_all(f, sv->file, &alen);
	fclose(f);
	if (alen != sv->len || memcmp(again, sv->text, sv->len) != 0) {
		unlink(tmp);
		die("%s changed while you were answering: nothing was changed; "
		    "run the command again", sv->file);
	}
	free(again);

	if (write_backup(sv->file, sv->text, sv->len, &sv->st, sv->backup,
	    sizeof(sv->backup)) == -1) {
		unlink(tmp);
		die("cannot keep the previous version of %s: %s; nothing was "
		    "changed", sv->file, strerror(errno));
	}
	if (rename(tmp, sv->file) == -1) {
		int err = errno;

		unlink(tmp);
		unlink(sv->backup);
		die("cannot replace %s: %s; nothing was changed", sv->file,
		    strerror(err));
	}
	sync_dir(sv->dir);
	release_signals();
}

int
save_restart(struct save *sv)
{
	char tmp[PATH_MAX];
	char *const restart[] = { "rcctl", "restart", "dhcpd", NULL };

	/* If dhcpd fails, the old file goes back before dhcptool stops. */
	hold_signals();
	if (save_run(SAVE_RCCTL, restart) == 0) {
		release_signals();
		return 0;
	}
	printf("dhcpd did not restart with the new file.\n");
	if (write_temp(sv->dir, sv->text, sv->len, &sv->st, tmp,
	    sizeof(tmp)) == -1 || rename(tmp, sv->file) == -1) {
		fprintf(stderr, "dhcptool: could not put %s back: %s; the "
		    "previous version is %s\n", sv->file, strerror(errno),
		    sv->backup);
		exit(1);
	}
	sync_dir(sv->dir);
	printf("%s is back as it was, and dhcpd is restarted with it:\n",
	    sv->file);
	save_run(SAVE_RCCTL, restart);
	exit(1);
}

void
save_offer_restart(struct save *sv, const char *running)
{
	putchar('\n');
	if (!sv->is_default) {
		printf("dhcpd reads %s, not %s,\nso it was not restarted.\n",
		    SAVE_CONF, sv->file);
		return;
	}
	printf("dhcpd reads its file only when it starts.\n");
	if (!ask_yes("Restart it now with rcctl restart dhcpd? [y/N]"))
		printf("Restart it later with: doas rcctl restart dhcpd\n");
	else if (save_restart(sv) == 0)
		printf("%s\n", running);
}
