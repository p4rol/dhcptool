# Copyright (c) 2024-2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# dhcptool: works with BSD make and GNU make.

PROG=		dhcptool
PREFIX?=	/usr/local
BINDIR?=	$(PREFIX)/bin
MANDIR?=	$(PREFIX)/man
FISHDIR?=	$(PREFIX)/share/fish/vendor_completions.d

CC?=		cc
CFLAGS?=	-O2 -g
WARNFLAGS=	-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wpointer-arith \
		-Wcast-qual -Wstrict-prototypes -Wmissing-prototypes \
		-Wformat=2 -Werror
ALL_CFLAGS=	$(WARNFLAGS) $(CFLAGS) -Isrc

SRCS=		src/dhcptool.c src/cmd_add.c src/cmd_check.c src/cmd_export.c \
		src/cmd_hosts.c src/cmd_leases.c src/cmd_netboot.c \
		src/cmd_remove.c src/cmd_subnets.c src/cmd_tidy.c src/add.c \
		src/check.c src/choose.c src/compat.c src/conf.c src/export.c \
		src/hosts.c src/lease.c src/local.c src/mem.c src/netboot.c \
		src/remove.c src/report.c src/save.c src/subnets.c src/tidy.c
LIBSRCS=	src/add.c src/check.c src/compat.c src/conf.c src/export.c \
		src/hosts.c src/lease.c src/mem.c src/netboot.c src/remove.c \
		src/report.c src/subnets.c src/tidy.c
HDRS=		src/add.h src/check.h src/choose.h src/compat.h src/conf.h \
		src/dhcptool.h src/export.h src/hosts.h src/lease.h \
		src/local.h src/mem.h src/netboot.h src/remove.h src/report.h \
		src/save.h src/subnets.h src/tidy.h

# Sanitiser build of the program and tests: make asan
SAN_FLAGS=	-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined \
		-fno-sanitize-recover=all

# Fuzzing needs clang with libFuzzer: make fuzz [FUZZ_TIME=seconds]
FUZZ_CC?=	clang
FUZZ_FLAGS=	-g -O1 -fsanitize=fuzzer,address,undefined \
		-fno-sanitize-recover=all
FUZZ_TIME?=	60
FUZZERS=	fuzz/fuzz_parse fuzz/fuzz_output fuzz/fuzz_conf
REPLAYERS=	fuzz/replay_parse fuzz/replay_output fuzz/replay_conf

ANALYZE_CC?=	clang

all: $(PROG)

$(PROG): $(SRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tests/test_lease: tests/test_lease.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_lease.c $(LIBSRCS)

tests/test_conf: tests/test_conf.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_conf.c $(LIBSRCS)

tests/test_check: tests/test_check.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_check.c $(LIBSRCS)

tests/test_subnets: tests/test_subnets.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_subnets.c $(LIBSRCS)

tests/test_add: tests/test_add.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_add.c $(LIBSRCS)

tests/test_tidy: tests/test_tidy.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_tidy.c $(LIBSRCS)

tests/test_remove: tests/test_remove.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_remove.c $(LIBSRCS)

tests/test_export: tests/test_export.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_export.c $(LIBSRCS)

tests/test_mem: tests/test_mem.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_mem.c $(LIBSRCS)

tests/test_netboot: tests/test_netboot.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_netboot.c $(LIBSRCS)

# dhcptool with tests/sigparent in place of dhcpd and rcctl, for
# tests/test_signal.sh.
SIGNAL_PATHS=	-DSAVE_DHCPD='"tests/sigparent"' -DSAVE_RCCTL='"tests/sigparent"' 		-DSAVE_CONF='"tests/signal-work/dhcpd.conf"'

tests/dhcptool-signal: $(SRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(SIGNAL_PATHS) $(LDFLAGS) -o $@ $(SRCS)

tests/sigparent: tests/sigparent.c
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/sigparent.c

# The fuzz harnesses, run over the seed inputs without libFuzzer.
fuzz/replay_parse: fuzz/fuzz_parse.c fuzz/replay.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ fuzz/fuzz_parse.c fuzz/replay.c $(LIBSRCS)

fuzz/replay_output: fuzz/fuzz_output.c fuzz/replay.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ fuzz/fuzz_output.c fuzz/replay.c $(LIBSRCS)

fuzz/replay_conf: fuzz/fuzz_conf.c fuzz/replay.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ fuzz/fuzz_conf.c fuzz/replay.c $(LIBSRCS)

TESTS=		tests/test_lease tests/test_conf tests/test_check \
		tests/test_subnets tests/test_add tests/test_tidy \
		tests/test_remove tests/test_export tests/test_mem \
		tests/test_netboot tests/dhcptool-signal tests/sigparent

test: $(PROG) $(TESTS) $(REPLAYERS)
	./tests/test_lease
	./tests/test_conf
	./tests/test_check
	./tests/test_subnets
	./tests/test_add
	./tests/test_tidy
	./tests/test_remove
	./tests/test_export
	./tests/test_mem
	./tests/test_netboot
	sh tests/run_cli.sh ./$(PROG)
	sh tests/test_size.sh ./$(PROG)
	sh tests/test_dhcpd.sh ./$(PROG)
	sh tests/test_local_ntp.sh ./$(PROG)
	sh tests/test_paths.sh ./$(PROG)
	sh tests/test_signal.sh
	sh tests/test_fish.sh ./$(PROG)
	sh tests/test_docs.sh
	sh tests/test_style.sh
	sh tests/test_licence.sh .
	./fuzz/replay_parse fuzz/corpus/*
	./fuzz/replay_output fuzz/corpus/*
	./fuzz/replay_conf fuzz/conf-corpus/*

asan:
	$(MAKE) clean
	$(MAKE) test CFLAGS="$(SAN_FLAGS)" LDFLAGS="$(SAN_FLAGS)"

fuzz/fuzz_parse: fuzz/fuzz_parse.c $(LIBSRCS) $(HDRS)
	$(FUZZ_CC) $(WARNFLAGS) $(FUZZ_FLAGS) -Isrc -o $@ fuzz/fuzz_parse.c $(LIBSRCS)

fuzz/fuzz_output: fuzz/fuzz_output.c $(LIBSRCS) $(HDRS)
	$(FUZZ_CC) $(WARNFLAGS) $(FUZZ_FLAGS) -Isrc -o $@ fuzz/fuzz_output.c $(LIBSRCS)

fuzz/fuzz_conf: fuzz/fuzz_conf.c $(LIBSRCS) $(HDRS)
	$(FUZZ_CC) $(WARNFLAGS) $(FUZZ_FLAGS) -Isrc -o $@ fuzz/fuzz_conf.c $(LIBSRCS)

fuzz: $(FUZZERS)
	mkdir -p fuzz/work/parse fuzz/work/output fuzz/work/conf
	./fuzz/fuzz_parse -max_total_time=$(FUZZ_TIME) -dict=fuzz/leases.dict \
	    -artifact_prefix=fuzz/work/ fuzz/work/parse fuzz/corpus
	./fuzz/fuzz_output -max_total_time=$(FUZZ_TIME) -dict=fuzz/leases.dict \
	    -artifact_prefix=fuzz/work/ fuzz/work/output fuzz/corpus
	./fuzz/fuzz_conf -max_total_time=$(FUZZ_TIME) -dict=fuzz/conf.dict \
	    -artifact_prefix=fuzz/work/ fuzz/work/conf fuzz/conf-corpus

analyze:
	for f in $(SRCS); do \
		$(ANALYZE_CC) --analyze --analyzer-output text \
		    -Xclang -analyzer-werror $(WARNFLAGS) -Isrc $$f \
		    -o /dev/null || exit 1; \
	done

lint-man:
	mandoc -Tlint -Wstyle dhcptool.1

install: $(PROG)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1 \
	    $(DESTDIR)$(FISHDIR)
	install -m 555 $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)
	install -m 444 dhcptool.1 $(DESTDIR)$(MANDIR)/man1/dhcptool.1
	install -m 444 dhcptool.fish $(DESTDIR)$(FISHDIR)/dhcptool.fish

clean:
	rm -f $(PROG) $(TESTS) $(REPLAYERS) $(FUZZERS) *.plist

.PHONY: all test asan fuzz analyze lint-man install clean
