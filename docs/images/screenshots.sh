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
# Make the screenshots in the README: run the dhcptool of this directory
# in a tmux(1) pane on made-up files and draw what the pane shows as SVG.
# Every command gets -f and -l with files in a new temporary directory,
# so the files of the machine are never read or changed, and times are
# in UTC, so no time zone shows. Run it from the top directory after
# make, on OpenBSD:
#
#   sh docs/images/screenshots.sh
set -eu
top=$(pwd)
[ -x "$top/dhcptool" ] || { echo "run make first, in the top directory" >&2; exit 1; }
out=$top/docs/images
d=$(mktemp -d)
sock=dhcptool-shots-$$
trap 'tmux -L "$sock" kill-server 2>/dev/null || true; rm -rf "$d"' EXIT

now=$(date -u +%s)
stamp() { date -u -r $((now + $1)) '+%w %Y/%m/%d %H:%M:%S'; }

cat >"$d/dhcpd.conf" <<'EOF'
option domain-name-servers 192.168.10.1;
option ntp-servers 192.168.10.1;

subnet 192.168.10.0 netmask 255.255.255.0 {
	option routers 192.168.10.1;
	range 192.168.10.100 192.168.10.200;

	host pi {
		hardware ethernet 00:00:5e:00:53:06;
		fixed-address 192.168.10.2;
	}
	host mini-1 {
		hardware ethernet 00:00:5e:00:53:01;
		fixed-address 192.168.10.4;
	}
	host nas {
		hardware ethernet 00:00:5e:00:53:05;
		fixed-address 192.168.10.5;
	}
	host pixel-01 {
		hardware ethernet 00:00:5e:00:53:94;
		fixed-address 192.168.10.9;
	}
	host printer {
		hardware ethernet 00:00:5e:00:53:10;
		fixed-address 192.168.10.5;
	}
	host laptop {
		hardware ethernet 00:00:5e:00:53:20;
		fixed-address 192.168.10.20;
	}
}
EOF

cat >"$d/dhcpd.leases" <<EOF
lease 192.168.10.104 {
	starts $(stamp -7200);
	ends $(stamp 36000);
	hardware ethernet 3c:22:fb:12:34:56;
	uid 01:3c:22:fb:12:34:56;
	client-hostname "Kitchen iPad";
}
lease 192.168.10.105 {
	starts $(stamp -3600);
	ends $(stamp 39600);
	hardware ethernet 02:00:00:00:00:05;
	uid 01:02:00:00:00:00:05;
	client-hostname "visitor";
}
EOF

T() { tmux -L "$sock" -f /dev/null "$@"; }
T new-session -d -x 92 -y 60 -c "$d" "env -i HOME=$d TERM=xterm LANG=C TZ=UTC \
    PATH=$top:/bin:/usr/bin:/sbin:/usr/sbin PS1='\$ ' sh"
T set-option -g status off
sleep 1

# Type a line and press Enter; an empty line is Enter alone.
type() {
	[ -z "$1" ] || T send-keys -l "$1"
	T send-keys Enter
	sleep "${2:-1}"
}

# The pane as SVG, without the last prompt and the blank lines after it.
svg() {
	T capture-pane -p -J | awk -v title="$1" '
	function esc(s) {
		gsub(/&/, "\\&amp;", s)
		gsub(/</, "\\&lt;", s)
		gsub(/>/, "\\&gt;", s)
		gsub(/ /, "\\&#160;", s)	# spaces that no renderer joins
		return s
	}
	function expand(s,	r, i, c) {
		r = ""
		for (i = 1; i <= length(s); i++) {
			c = substr(s, i, 1)
			if (c == "\t")
				do r = r " "; while (length(r) % 8)
			else
				r = r c
		}
		return r
	}
	{ line[NR] = expand($0); if ($0 != "" && $0 != "$ ") n = NR }
	END {
		cols = 0
		for (i = 1; i <= n; i++)
			if (length(line[i]) > cols)
				cols = length(line[i])
		cw = 8.45; lh = 19; pad = 20; bar = 34
		w = int(2 * pad + cols * cw + 0.5)
		h = bar + 18 + (n - 1) * lh + pad
		printf "<svg xmlns=\"http://www.w3.org/2000/svg\" " \
		    "width=\"%d\" height=\"%d\" viewBox=\"0 0 %d %d\" " \
		    "role=\"img\">\n", w, h, w, h
		printf "<title>%s</title>\n", esc(title)
		printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" " \
		    "fill=\"#1f2328\"/>\n", w, h
		printf "<circle cx=\"20\" cy=\"17\" r=\"6\" fill=\"#ff5f56\"/>\n"
		printf "<circle cx=\"40\" cy=\"17\" r=\"6\" fill=\"#ffbd2e\"/>\n"
		printf "<circle cx=\"60\" cy=\"17\" r=\"6\" fill=\"#27c93f\"/>\n"
		printf "<g font-family=\"ui-monospace, SFMono-Regular, Menlo, " \
		    "Consolas, &quot;Liberation Mono&quot;, monospace\" " \
		    "font-size=\"14\" fill=\"#e6edf3\">\n"
		for (i = 1; i <= n; i++) {
			y = bar + 18 + (i - 1) * lh
			s = line[i]
			if (s ~ /^\$ /)
				printf "<text x=\"%d\" y=\"%d\"><tspan " \
				    "fill=\"#7ee787\">$</tspan><tspan " \
				    "font-weight=\"bold\">%s</tspan></text>\n",
				    pad, y, esc(substr(s, 2))
			else if (s != "")
				printf "<text x=\"%d\" y=\"%d\">%s</text>\n",
				    pad, y, esc(s)
		}
		printf "</g>\n</svg>\n"
	}'
}

type clear
type 'dhcptool check -f dhcpd.conf -l dhcpd.leases'
type 'dhcptool hosts -f dhcpd.conf'
type 'dhcptool subnets -f dhcpd.conf -l dhcpd.leases'
svg "dhcptool check, hosts and subnets on a made-up dhcpd.conf" \
    >"$out/overview.svg"

type clear
type 'dhcptool add -L -f dhcpd.conf -l dhcpd.leases'
type 1
type ''
type ''
type ''
type ''
type y 2
svg "dhcptool add -L adds a host from the lease of a client" \
    >"$out/add.svg"

echo "wrote $out/overview.svg and $out/add.svg"
