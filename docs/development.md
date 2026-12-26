# Development

How dhcptool is tested, how it reads its two files, and what a release is
checked with. The rules for the text people read are in
[writing.md](writing.md).

## Make targets

| Command          | What it runs                                                          |
|------------------|-----------------------------------------------------------------------|
| `make test`      | unit tests, CLI tests, dhcpd -n and NTP-default tests, the fish completions, the document and style checks, the three fuzz harnesses over the seed inputs |
| `make asan`      | the same, built with AddressSanitizer and UBSan (clang or gcc)        |
| `make analyze`   | the clang static analyser, warnings as errors                         |
| `make lint-man`  | `mandoc -Tlint` on the manual                                          |
| `make fuzz`      | libFuzzer on each harness (`FUZZ_TIME=60` seconds each by default)    |

Releases are tested on OpenBSD with `make test` and `make lint-man`.
`make asan`, `make analyze` and `make fuzz` need clang's sanitiser
runtimes, static analyser and libFuzzer, which OpenBSD's base clang does
not ship; they are not part of the release checks.

Every bug fix comes with a test that fails without it.

## Tests

- `tests/test_lease.c`: the lease reader, writer and reports, at the function
  level.
- `tests/test_conf.c`: the dhcpd.conf reader and the hosts reports, and
  where each host's host-name comes from.
- `tests/test_check.c`: the subnets and ranges the reader records, and each
  check, with a case that must find something and one that must not.
- `tests/test_subnets.c`: subnet sizes for prefixes and other netmasks,
  ranges, fixed addresses, lease counts, shared-network totals, table and
  CSV.
- `tests/test_add.c`: every check on an answer, suggestions and free counts,
  where NTP servers reach a subnet, and placing a host block in many
  layouts, each result read back.
- `tests/test_remove.c`: finding hosts by name, MAC and address, and what
  goes with a block (comments above and after it, a doubled blank line),
  each result read back with the other hosts unchanged.
- `tests/test_tidy.c`: the indent unit, depths around comments, strings and
  one-line blocks, line ends, and the checks made before saving.
- `tests/test_export.c`: which hosts and addresses are exported under which
  name, repeated lines, and the note for each one left out.
- `tests/test_mem.c`: `mem_grow()`, which every growing array uses, and
  the `reallocarray` and `strtonum` that `src/compat.c` gives systems
  without them.
- `tests/test_netboot.c`: how the reader follows `filename` and
  `next-server` (own, inherited, refused), the boot file and boot server
  answers, the default boot server, the new text in many layouts (lines,
  one-line hosts, CRLF, comments, inherited boot files) with each result
  verified, the `check` finding for a `filename` outside a host block,
  `check -T` against a real directory, `export netboot` and `hosts -b`.
- `tests/test_dhcpd.sh`, `tests/test_local_ntp.sh`: `add` with the real
  `dhcpd -n` and this machine's addresses; skipped where those are missing.
- `tests/test_paths.sh`: a file whose backup name would not fit in
  `PATH_MAX` is refused before any question.
- `tests/test_signal.sh`: SIGINT while `dhcpd -n` or `rcctl` runs, with
  `tests/sigparent.c` standing in for both in `tests/dhcptool-signal`, a
  build that names them and the file dhcpd reads in `SAVE_DHCPD`,
  `SAVE_RCCTL` and `SAVE_CONF`. The save goes on to the end, or the old
  file goes back.
- `tests/test_fish.sh`: `dhcptool.fish` against the program. Each command
  of `src/dhcptool.c` and each letter of its `getopt` string in
  `src/cmd_*.c` must be completed, and the file's copy of each `getopt`
  string (which its reader of the command line uses) must be the
  program's. Where fish is installed, fish must read the file, lay it out
  as `fish_indent` does, and complete 28 command lines on a test
  `dhcpd.conf` as expected: the host names after `-f` given in each
  form, none after the host, `off` and known boot files for `netboot`,
  files for `-f` and `-l`, directories for `-T`. Without fish, only the
  tables are checked.
- `tests/test_docs.sh`: the README, the manual and these documents against
  the code, with `tests/man_prose.awk` giving it the manual's prose
  (see [writing.md](writing.md#checks)).
- `tests/test_style.sh`: no line of C is longer than 80 columns, with
  tabs at every 8th column, as style(9) asks.
- `tests/test_licence.sh`: each C file, script, the fish completions,
  the manual and the makefile start with the notice in `LICENSE`.
- `tests/cli/cases/*`: one directory per command line, with its input file and
  the expected output, errors and exit status. `UPDATE=1 sh tests/run_cli.sh
  ./dhcptool` rewrites the expected files; review the diff before committing.

## Fuzzing

Each harness says at its top what it checks for any input:

- `fuzz/fuzz_parse.c`: any lease file is read without a crash, and every
  record kept is written back in dhcpd's format and read again unchanged.
- `fuzz/fuzz_output.c`: the lease table and CSV are printable ASCII, and the
  CSV reads back to the same addresses and host names.
- `fuzz/fuzz_conf.c`: any dhcpd.conf is read without a crash; every host
  kept is written back as a host block and read again unchanged; the hosts
  table and CSV are printable ASCII; the checks, alone and with the input
  also read as a lease file, give findings in line order on lines that
  exist; the subnet counts add up (leased + abandoned + free = range, and so
  on); a host added to a clean file reads back cleanly; tidy keeps every
  line and token and changes nothing a second time; the export is
  well-formed lines of names the hosts are given, none twice, with a note
  for every host left out; a host's own `filename` and `next-server`
  statements lie inside its block; giving the first and the last host of a
  clean file a boot file, then taking it away, changes only that host's
  boot file and boot server; and the boot table, CSV and `export netboot`
  are printable ASCII.

New fuzz inputs go to `fuzz/work/` (not committed). Copy any that find a bug
into `fuzz/corpus/` (lease files) or `fuzz/conf-corpus/` (dhcpd.conf files)
along with the fix, so `make test` replays them.

## Screenshots

`docs/images/screenshots.sh` makes the two screenshots in the README. It
runs `./dhcptool` in a tmux pane on made-up files in a temporary directory,
and writes what the pane shows as SVG. The files of the machine are never
read. Run it on OpenBSD after `make`, from the top directory. Run it again
when the output of `check`, `hosts`, `subnets` or `add` changes.

## How a command is written

The longer commands, such as `src/cmd_add.c`, read their options into a
struct with `options()`. Then `cmd_add()` calls one function for each
step, and each step takes that struct. The logic that the unit tests call
is in the other files of `src/`, such as `src/add.c`. A function that
needs many values takes a struct of them, such as `struct add_ctx`.

## OpenBSD's functions elsewhere

dhcptool uses `reallocarray(3)` and `strtonum(3)`. `src/compat.h` renames
them to the versions in `src/compat.c` on other systems, for the tests and
fuzzing done there; on OpenBSD both files are empty. Include `compat.h`
after the system headers.

## What the commands do, in detail

The manual says what each command does for the person using it. These are
the rules behind it, which the tests hold the code to.

**add.** An answer is refused if the MAC address or the host name is
already in the file, or if the address is in no subnet, outside the subnet
chosen, in a dynamic range, already fixed, named in an option statement
(such as the router's), leased to another client, one of this machine's
own, or the network or broadcast address of its subnet. With more than one
subnet, the list gives each subnet's free addresses outside its ranges; the
default is the subnet of the client's lease, or else the first with a free
address. The suggested address is the first that is none of the above. When
the subnet, its shared-network or the top of the file gives NTP servers, the
default answer is to use them, shown as `use the subnet's: 192.168.10.1`,
and the host gets none of its own. A name such as `pool.ntp.org` is taken,
with a warning: dhcpd looks names up when it starts, and does not start if
it cannot. The new block goes into the first subnet that holds its address,
after the last host directly in it, indented as that host is. Before
saving, the new file must read without problems and `check` must find no
problem on the new host's lines; the leases are left out of that check, as
the client's own dynamic lease is expected until it renews.

**check.** Hosts with the same hardware address are allowed when their
fixed addresses are on different networks: dhcpd gives a client the address
on the network it asks from. On one network only the first such host
counts, and a later one is reported as never used. A fixed address leased to
another hardware address was given out dynamically, as dhcpd does not write
fixed-address leases to the lease file. The ranges of the subnets in one
shared-network are counted together for `-t`, as dhcpd gives a client an
address from any range of its shared network. A `filename` at the top of the
file, in a `shared-network` or in a `subnet` is reported, as every client
there gets the boot file and netboots if its firmware tries the network
first. One in a `group` is not: only the hosts in it get it. With `-T DIR`,
each host's boot file, its own or inherited, is looked up as `DIR/FILE`,
with leading `/` taken off as tftpd's chroot does. It must exist, be a
regular file and be readable by others (`S_IROTH`), as tftpd sends only
such files. `check` unveils `DIR` read-only and keeps `rpath` for this; a
symbolic link that points outside `DIR`, such as an absolute one that
tftpd would resolve inside its chroot, is reported as missing.

**export.** The name of a host is the one dhcpd gives in option host-name:
the host's own (the last if there are several); else one set before the host
in a block around it, or at the top of the file; else, with
`use-host-decl-names` on there, the name of the host block. A setting
reaches only the blocks that start after it. A name in hex, an empty one,
one longer than 253 bytes, or one with blanks, `#` or bytes that are not
printable ASCII is left out. So is a fixed address that is a DNS name:
dhcpd looks it up when it starts, and the names would then depend on DNS. A
line that would repeat one already written, as with two hosts for one
client, is written once. If any part of the file cannot be read, `export`
writes nothing, so that a program reading its output never takes a short
list for the whole one.

**export netboot.** A host netboots when it has a `filename`, its own or
inherited. Its line is `NAME MAC ADDRESS FILE SERVER`, tab-separated: the
host block's name (the one `remove` and `netboot` take), the Ethernet
address, the first literal IPv4 fixed address or `-`, the boot file and
the `next-server` word as written or `-`. A host without a 6-byte Ethernet
address, or whose boot file is empty, over 255 bytes, or has blanks or
bytes that are not printable ASCII, is left out with a note. The same rule
about problems applies as for `export hosts`.

**netboot.** The host is chosen as for `remove` (`src/choose.c`). Its own
`filename` and `next-server` statements go: a statement alone on its line
(a comment after it is allowed) takes the line with it, otherwise the
statement and the blanks after it. Unless the answer is `off`,
`next-server SERVER;` and `filename "FILE";` are added: on lines of their
own before the `}` line, indented as the host's first statement (or one
level in from `host`), with the line end the file already uses; or, when
`}` shares its line, just before it. A boot file is refused if it is empty,
longer than 127 bytes (the BOOTP `file` field is 128 with its last 0), or
has a blank, `"`, `\` or a byte that is not printable ASCII; a boot server
if it is not an IPv4 address, or is 0.0.0.0 or 255.255.255.255. Names are
refused, as dhcpd looks them up when it starts. The default boot server is
the host's own IPv4 `next-server`, else this machine's address on the
subnet of the host's first fixed address, else on the subnet it is in. A
host with more than 8 such statements of its own is refused. Before
saving, the new file must read without problems, every host must equal
the old one in order (`conf_host_equal`), no other host's boot file or
boot server may differ, and this host must have exactly the boot file and
boot server asked for, as its own, or none of its own after `off`
(`netboot_verify()`). With `off`, a boot file inherited from a block
around the host stays, and `netboot` says so; with nothing of its own to
take, it changes nothing.

**remove.** The host block goes with the comment lines directly above it
(no blank line between) and a comment after its `}` on the same line. If
that leaves two blank lines together, one of them goes too. Before saving,
every other host must read back unchanged and in order.

**tidy.** The unit is what most lines one level deep already use, or a tab
if none do. A line that starts with `}` is one level out. A line inside a
quoted string that runs over more than one line is not touched, and neither
is the order or text of any line. Before saving, `tidy` checks that each
line has the same text as before once its blanks are set aside, and that
dhcpd's tokens are the same.

**leases.** A lease the client has released shows as expired, though an
older record for the address has not ended: the last record counts. In the
names clients give, a backslash is written as `\\`, and each byte that is
not printable ASCII, a space included, as a backslash and three octal
digits.

**subnets.** An address in two overlapping ranges counts once. A fixed
address or lease that more than one subnet holds counts in the first of
them in the file, as in dhcpd. Used is rounded down, so only a full range
shows 100%. In CSV, prefix is empty for a netmask that is not a prefix.

**Parts that cannot be read.** In the configuration file these are: a host
that cannot be read, which is skipped; a hardware or fixed-address statement
given twice; an option host-name or use-host-decl-names statement that dhcpd
would refuse; a `filename` that is not one quoted string, or a
`next-server` that is not one address or name (dhcpd refuses both, as
`dhcpd -n` on OpenBSD 8.0 showed); and a mistake in the structure of the
file, such as a missing `;` or `}`.

## How the files are read

**dhcpd.conf.** The reader splits tokens as dhcpd's `conflex.c` does, not
lines: a host block may sit on one line or spread over several, `#` starts a
comment after any token, and a `}` in a comment or a string does not end a
block. From `host` blocks it reads `hardware`, `fixed-address`,
`option host-name` and whether there is an `option dhcp-client-identifier`;
from `subnet` blocks their `range` statements; `option ntp-servers` from
subnets, shared networks and the top of the file; and which subnets share a
`shared-network`. Every address an option names, such as the router's, is
taken for `add`. `option host-name` and `use-host-decl-names` are followed
through the blocks as dhcpd's `confpars.c` follows them: each block starts
with a copy of the settings around it, so a setting reaches only the blocks
that start after it. `filename` and `next-server` are followed the same
way; a host's own statements are also kept by position, for `netboot`, and
a `filename` outside every host block is kept with the block it is in, for
`check`. Everything else is skipped, but its braces still count.
A host that cannot be read is skipped with a message giving its line number.

**dhcpd.leases.** The reader follows `write_lease()` in OpenBSD's
`usr.sbin/dhcpd/db.c`: one statement per line, statements in any order,
`uid`, `client-hostname` and the rest optional. dhcpd writes host names
between quotes without escaping them, so a quoted value is everything
between the first and the last `"` on its line. A record that cannot be read
is skipped with a message giving its line number; the rest of the file is
still read.
