#!/bin/sh
#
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
# dhcptool.fish against the program. Each command of src/dhcptool.c and
# each option of its getopt(3) string in src/cmd_*.c is completed, and the
# file's copy of each getopt string is the program's. Where fish is
# installed, fish reads the file and gives the expected completions for
# command lines on a test dhcpd.conf.
set -u
prog=${1:-./dhcptool}
file=dhcptool.fish
fail=0
lines=0
problem() { printf 'test_fish: %s\n' "$*" >&2; fail=1; }
export LC_ALL=C

commands=$(sed -n 's/^[[:space:]]*{ "\([a-z]*\)",.*/\1/p' src/dhcptool.c)
[ "$(printf '%s\n' "$commands" | grep -c .)" -ge 5 ] ||
    problem "commands not read from src/dhcptool.c: $commands"

# The getopt(3) string of a command, as the program has it.
optstring_c() {
	sed -n 's/.*getopt(argc, argv, ":\([^"]*\)").*/\1/p' "src/cmd_$1.c"
}

# The getopt(3) string of a command, as __dhcptool_optstring has it.
optstring_fish() {
	awk -v c="$1" '/^function __dhcptool_optstring/ { on = 1 }
	    on && /^end/ { exit }
	    on && $1 == "case" { want = ($2 == c) }
	    on && want && $1 == "echo" { print $2; exit }' "$file"
}

# The option letters a command is completed with, one a line.
letters_fish() {
	awk -v c="$1" -v q="'" '
	index($0, "-n " q "__dhcptool_using ") == 0 { next }
	{
		cond = substr($0, index($0, "__dhcptool_using ") + 17)
		cond = substr(cond, 1, index(cond, q) - 1)
		n = split(cond, cs, " ")
		if (!match($0, / -s [^ ]/))
			next
		letter = substr($0, RSTART + 4, 1)
		for (i = 1; i <= n; i++)
			if (cs[i] == c)
				print letter
	}' "$file"
}

# The letters of a getopt(3) string, one a line, sorted.
letters_of() {
	printf '%s' "$1" | tr -d ':' | fold -w 1 | sort
}

options=0
for command in $commands; do
	grep -q "^complete -c dhcptool -n __dhcptool_needs_command -a $command -d " \
	    "$file" || problem "$file does not complete the command $command"
	c=$(optstring_c "$command")
	[ -n "$c" ] || problem "no getopt string in src/cmd_$command.c"
	f=$(optstring_fish "$command")
	[ "$c" = "$f" ] ||
	    problem "$command: the getopt string is \"$c\", but $file has \"$f\""
	want=$(letters_of "$c" | tr -d '\n')
	have=$(letters_fish "$command" | sort | tr -d '\n')
	[ "$want" = "$have" ] ||
	    problem "$command: the options are \"$want\", but $file completes \"$have\""
	options=$((options + ${#want}))
done
n=$(printf '%s\n' "$commands" | grep -c .)

if ! command -v fish >/dev/null 2>&1; then
	[ "$fail" = 0 ] || exit 1
	echo "test_fish: no fish, so only the tables were checked: $n commands, $options options"
	exit 0
fi

fish --no-execute "$file" || problem "fish cannot read $file"
if command -v fish_indent >/dev/null 2>&1; then
	fish_indent --check "$file" ||
	    problem "$file is not laid out as fish_indent lays it out"
fi

tmp=$(mktemp -d /tmp/dhcptool-fish.XXXXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/bin" "$tmp/completions" "$tmp/none" "$tmp/work" "$tmp/work/tftp"
ln -s "$(cd "$(dirname "$prog")" && pwd)/$(basename "$prog")" \
    "$tmp/bin/dhcptool"
cp "$file" "$tmp/completions/"
: >"$tmp/work/plain"
cat >"$tmp/work/dhcpd.conf" <<'EOF'
subnet 192.168.1.0 netmask 255.255.255.0 {
	range 192.168.1.100 192.168.1.200;
	host alpha {
		hardware ethernet 02:00:00:00:00:01;
		fixed-address 192.168.1.10;
	}
	host beta {
		hardware ethernet 02:00:00:00:00:02;
		fixed-address 192.168.1.11;
		filename "bios/auto_install";
		next-server 192.168.1.1;
	}
	host gamma {
		hardware ethernet 02:00:00:00:00:03;
		fixed-address 192.168.1.12;
		filename "bios/auto_install";
	}
}
EOF

# What fish completes for the command line $1, in $tmp/work, with only
# this file's completions: one a line, with its description after a tab.
# fish sources the file: fish 4.2 does not autoload completions for
# complete -C in fish -c, as 4.9 does. fish_complete_path is an empty
# directory, so no installed copy is loaded beside it.
completions() {
	(cd "$tmp/work" && env PATH="$tmp/bin:$PATH" \
	    XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" \
	    fish --no-config -c \
	    'set fish_complete_path $argv[1]; source $argv[3]; complete -C $argv[2]' \
	    "$tmp/none" "$1" "$tmp/completions/$file") 2>"$tmp/err"
	[ ! -s "$tmp/err" ] ||
	    problem "\"$1\": fish wrote errors: $(cat "$tmp/err")"
}

# The completions for the command line $1 must be $2: the words only,
# sorted, separated by spaces.
expect() {
	lines=$((lines + 1))
	got=$(completions "$1" | cut -f 1 | sort | tr '\n' ' ')
	got=${got% }
	[ "$got" = "$2" ] || problem "\"$1\" gives \"$got\", not \"$2\""
}

expect "dhcptool " "$(printf '%s\n' $commands | sort | tr '\n' ' ' |
    sed 's/ $//')"
expect "dhcptool -" "-V -h"
for command in $commands; do
	expect "dhcptool $command -" "$(letters_of "$(optstring_c "$command")" |
	    sed 's/^/-/' | sort | tr '\n' ' ' | sed 's/ $//')"
done

# Host names for remove and netboot, from the file given with -f, however
# it is given; the value of another option is not the host.
hosts="alpha beta gamma"
expect "dhcptool remove -f dhcpd.conf " "$hosts"
expect "dhcptool remove -yf dhcpd.conf " "$hosts"
expect "dhcptool remove -fdhcpd.conf " "$hosts"
expect "dhcptool remove -l leases -f dhcpd.conf " "$hosts"
expect "dhcptool remove -f dhcpd.conf -- " "$hosts"
expect "dhcptool netboot -s 192.168.1.1 -f dhcpd.conf " "$hosts"
completions "dhcptool remove -f dhcpd.conf " |
    grep -q "^alpha	192.168.1.10\$" ||
    problem "remove: alpha does not have its address as the description"

# One host only, and getopt(3) stops at it: no options after it.
expect "dhcptool remove -f dhcpd.conf alpha " ""
expect "dhcptool remove -f dhcpd.conf alpha -" ""

# A file that cannot be read gives no names, and no errors.
expect "dhcptool remove -f missing.conf " ""

# netboot: after the host, off or a boot file a host has, given once.
expect "dhcptool netboot -f dhcpd.conf alpha " "bios/auto_install off"
completions "dhcptool netboot -f dhcpd.conf alpha " |
    grep -q "^bios/auto_install	boot file of beta\$" ||
    problem "netboot: the boot file does not name the host that has it"
expect "dhcptool netboot -f dhcpd.conf alpha off " ""

expect "dhcptool export " "hosts netboot"
expect "dhcptool hosts " ""

# Files for -f and -l, directories for -T, nothing for an address.
expect "dhcptool add -f " "dhcpd.conf plain tftp/"
expect "dhcptool remove -l " "dhcpd.conf plain tftp/"
expect "dhcptool check -T " "tftp/"
expect "dhcptool add -i " ""

[ "$fail" = 0 ] || exit 1
echo "test_fish: $n commands, $options options, $lines command lines completed as expected"
