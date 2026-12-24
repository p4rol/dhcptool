# Changes

## 0.10.1 (2026-12-24)

dhcptool is free software under the ISC licence. Nothing that a command
prints, asks or writes changes.

- **`LICENSE`** holds the licence, and each source file starts with the
  same notice. `tests/test_licence.sh`, part of `make test`, checks it.
- The manual names the author.
- The examples and tests use made-up host names, addresses and MAC
  addresses.

## 0.10.0 (2026-12-04)

Completions for the fish shell. Nothing that a command prints, asks or
writes changes.

- **`dhcptool.fish`** completes the commands and the options of each
  command, with a short description of each. After `remove` and `netboot`
  it completes the names of the hosts, with the address of each. After the
  host, `netboot` completes `off` and the boot files that hosts already
  have. `export` completes `hosts` and `netboot`. `-f` and `-l` complete
  files, and `check -T` directories.
- The names come from `dhcptool hosts -c`, on the file that `-f` gives, or
  `/etc/dhcpd.conf`. The completions read the command line as `getopt`
  does, so `-yf FILE`, `-fFILE` and the value of `-l` are read correctly,
  and nothing comes after the host.
- They also work after `doas`. They need fish 3.7 or later.
- **`make install`** puts the file in
  `/usr/local/share/fish/vendor_completions.d`, where fish finds it.

Tests: `tests/test_fish.sh`, in `make test`, fails when a command or an
option of the program is not completed, or when the file's copy of a
`getopt` string differs from the program's. With fish installed, it also
checks the file with `fish --no-execute` and `fish_indent --check`, and
completes 28 command lines on a test `dhcpd.conf`. Two mistakes in the
first draft failed it: fish 4 has no `?` wildcard, so `-?*` matched no
option, and fish does not run `(math ...)` inside an index in double
quotes. `tests/test_docs.sh` now holds the descriptions in the file to the
retired words and UK spelling. `make asan`, `make analyze` and `make fuzz`
were not run: nothing in the C changed but the version.

## 0.9.0 (2026-11-30)

Netboot. A client netboots when dhcpd gives it a boot file (`filename`),
which it fetches with TFTP from a boot server (`next-server`).

- **`dhcptool netboot [-Dy] [-f file] [-s address] [host [file | off]]`**
  gives one host a boot file and a boot server, or takes them away with
  `off`. It writes both in the host block, in place of any that are there,
  and changes nothing else. The default boot server is this machine's own
  address on the subnet of the host. The save, the backup and the restart
  offer are as for `add` and `remove`.
- **`check` finds a `filename` outside a host block**, at the top of the
  file, in a shared-network or in a subnet. Every client there gets that
  boot file. A `filename` in a group is not reported.
- **`check -T dir`** also checks the boot file of each host that netboots:
  it must be a file in `dir`, the directory that tftpd serves, and everyone
  must be able to read it.
- **`hosts -b`** lists only the hosts that netboot, with their boot file
  and boot server. In CSV, the fields `filename` and `next_server` follow.
- **`export netboot`** writes one line for each host that netboots:
  name, MAC address, first fixed address, boot file and boot server,
  separated by tabs.
- The reader now follows `filename` and `next-server` into host blocks, as
  dhcpd does. A `filename` that is not one quoted string, or a
  `next-server` that is not one address or name, is a problem: `dhcpd -n`
  refuses both.
- `remove` and `netboot` share one way to choose a host (`src/choose.c`),
  and `add` and `netboot` one way to find this machine's addresses
  (`src/local.c`). `remove` and `add` behave as before.
- The manual's limit is now 2300 words of prose, not 1900: it has 2207,
  with a section for `netboot`.

Tests: `tests/test_netboot.c` (155 checks) covers the reader, the answers,
the new text in many layouts, `netboot_verify()`, both `check` findings,
`export netboot` and `hosts -b`. 22 new CLI cases run each new command and
option, refusals included. `fuzz/fuzz_conf.c` gives the first and last host
of each clean seed a boot file, then takes it away, and checks that nothing
else changes. `make asan`, `make analyze` and `make fuzz` were not run:
OpenBSD's base clang lacks them, and dhcptool is tested on OpenBSD only.

## 0.8.4 (2026-11-24)

A shorter manual, in plain English. Nothing that a command prints, asks or
writes changes.

- **The manual says how to use each command**, in 1817 words of prose, not
  3160. Each sentence has at most 25 words. The rules behind each command,
  such as where `add` puts a host, are now in `docs/development.md`.
- **EXIT STATUS** starts with OpenBSD's usual sentence, then gives the
  exceptions.
- **"host declarations"** is now "hosts". The check of retired words read
  the manual's source line by line, and the phrase was split over two
  lines.

Tests: `tests/test_docs.sh` now reads the manual as `mandoc` shows it, with
`tests/man_prose.awk`. It checks the length of each sentence, the number of
words, the retired words and the spelling. On the old manual it finds 33
long sentences, 3160 words and "host declaration".

## 0.8.3 (2026-11-23)

Readability, closer to OpenBSD's style(9). Nothing that a command prints,
asks or writes changes.

- **80 columns.** No line of C is longer than 80 columns, with a tab to
  the next multiple of 8. Before, 200 lines were longer. Each command's
  help text is now a string at the top of its file.
- **Shorter functions.** The longest function had 312 lines; now none has
  more than 88. `add`, `remove`, `tidy`, `check` and `leases` read their
  options with `options()`, then call one function for each step.
- **Fewer parameters.** `struct add_ctx` holds what an address is checked
  against: the file, the leases, the time and this machine's addresses.
  `add_check_ip()` takes 7 parameters, not 10. The lease checks take 5,
  not 9.
- `add` and `remove` share one offer to restart dhcpd,
  `save_offer_restart()`.

Tests: `tests/test_style.sh`, run by `make test`, fails on a line longer
than 80 columns. Every CLI case passes without a change. On the real
files, `hosts`, `check`, `subnets`, `leases`, `export`, `tidy -n` and
each `-h` give the same output as 0.8.2.

## 0.8.2 (2026-11-23)

Hardening, closer to OpenBSD's own practice. Nothing changes for a file
that was saved without trouble before.

- **An interrupt while saving** waits until the file is whole again.
  SIGHUP, SIGINT and SIGTERM are held from the test with `dhcpd -n` to the
  rename. They are also held while `rcctl restart dhcpd` runs and the old
  file goes back if dhcpd does not start. Before, a Ctrl-C there left a
  temporary file in the directory, or the new file after a failed restart.
  `dhcpd -n` and `rcctl` themselves still stop at once.
- **A path too long for its backup** is refused before any question:
  "FILE: the path is too long to keep a backup next to it; nothing was
  changed". Before, a file name near `PATH_MAX` gave a backup whose name
  was cut short, without `.bak`. Every name the save makes is now checked.
- **Growing arrays** all use one function, `mem_grow()`, built on
  `reallocarray(3)`. Eight arrays checked for overflow by hand, and tidy's
  list of changes did not check.
- **Numbers in answers and options** are read with `strtonum(3)`. The
  answers accepted are the same as before.
- `src/compat.c` gives other systems `reallocarray` and `strtonum`, for the
  tests and fuzzing done there.

Tests: `tests/test_mem.c`, `tests/test_paths.sh` and
`tests/test_signal.sh`, all run by `make test`. Each fails without its
change: a plain `realloc` in `mem_grow()`, no check of the backup name,
and signals not held during the save or during the restart.

## 0.8.1 (2026-11-23)

The README is shorter, and the text people read follows the rules of
`docs/writing.md`. These rules come from ASD-STE100 (Simplified Technical
English), without its dictionary.

- **The README** starts with a table of the commands, which now includes
  `check`. Short examples follow, then the pipe to unboundtool and the
  install steps.
- **The developer detail** moved to `docs/development.md`: the tests, the
  fuzz harnesses, how the two files are read, and the release checks.
- **One word, one meaning.** A client is now always a "client", not a
  "device" or a "machine". A host is a "host", not a "host entry" or a
  "host declaration". This changes the questions and messages of `add`,
  `remove` and `hosts -h`.
- **The README** no longer says that the program runs under
  `pledge("stdio")`. Each command keeps only the rights it needs.

Tests: `tests/test_docs.sh`, run by `make test`, checks the README's
sentences and steps, the retired words, the table of commands, named files,
links and UK spelling. Each check was confirmed to fail on a README or
string that breaks its rule.

## 0.8.0 (2026-11-23)

### New: dhcptool export

`dhcptool export [-f file] hosts` writes the hosts of dhcpd.conf as
`hosts(5)` lines, `ADDRESS<tab>NAME`, for another tool to read: the first
use is `dhcptool export hosts | doas unboundtool import`, which keeps
unbound's names for these hosts in a file of their own. dhcptool stays
about DHCP; what becomes of the names in DNS is the reader's business.

- One line for each literal IPv4 address in a host's `fixed-address`, in
  file order; a line already written (two hosts for one machine) is not
  written again.
- The name is the one dhcpd gives the client in `option host-name`, worked
  out as dhcpd's `confpars.c` does: the host's own (the last one counts),
  else one set earlier in a block around it, else the host block's name when
  `use-host-decl-names` is on there. Each block starts with a copy of the
  settings around it, so a setting reaches only blocks that start after it.
- Left out, with a note on standard error giving the line: hosts with no
  `fixed-address`, hosts given no name, a host-name given as hex bytes,
  empty, longer than 253 bytes or not one word of printable ASCII without
  `#`, and fixed addresses that are DNS names (dhcpd looks those up when it
  starts).
- If any of the file cannot be read, nothing is written to standard output
  and it exits 1, so that a reader never takes a short list for the whole.

### Reader

- It reads `option host-name` and `use-host-decl-names` and follows them
  through the blocks. Values dhcpd refuses, so that it does not start, are
  now problems for every command: an `option host-name` that is neither a
  quoted string nor hex bytes, a `use-host-decl-names` that is not on, off,
  true or false, and `use-host-decl-names` inside a host block.

Tests: `tests/test_conf.c` (where names come from, values, problems),
`tests/test_export.c`, CLI cases `export-*`, and `fuzz_conf` checks the
host-name of every host and that every export line is well-formed, comes
from a host, appears once, and that every host left out has a note.

## 0.7.1 (2026-11-17)

- add: when the file already gives the subnet NTP servers, the NTP
  question's default is no longer "none" but says what the host gets
  without servers of its own, such as `[use the subnet's: 192.168.10.1]`
  (or the shared network's, or the file's). Taking it adds no per-host
  servers, as "none" did. The reader keeps the `option ntp-servers` values.

## 0.7.0 (2026-11-17)

### New: dhcptool remove

`doas dhcptool remove [-Dy] [-f file] [-l file] [name | mac | address]`
takes a host out of dhcpd.conf. Without an argument it lists the hosts and
asks which, by number, name, MAC or address; an answer that matches nothing
is refused and asked again, and when several hosts match (such as hosts
sharing a MAC address) it asks which of them.

- The block goes with the comment lines directly above it, a comment after
  its `}` on the same line, and one of two blank lines it would leave
  together. Lines inside a quoted string are never taken for comments.
- It shows the lines that go, with their numbers, and asks. Before saving,
  every other host must read back unchanged and in order; then it saves as
  `add` does (dhcpd -n, dated backup) and offers to restart dhcpd.
- Backups are never deleted, by this or any command.

Tests: `tests/test_remove.c`, CLI cases `remove-*`, and `fuzz_conf` removes
the first and last host of every clean input and checks the rest.

## 0.6.0 (2026-11-17)

### New: dhcptool tidy

`doas dhcptool tidy [-Dny] [-f file]` indents dhcpd.conf evenly: each line
by how deep it is in `{ }` blocks, one unit a level, the unit being what
most lines one level deep already use (a tab if none do); blanks at line
ends go. It lists the lines that change, asks, and saves as `add` does
(dhcpd -n, dated backup). Before saving it checks that every line has the
same text once blanks are set aside and that dhcpd reads the same tokens.
`-n` only lists the changes (exit 1 if any) and needs no root. Lines inside
a string over several lines are not touched. Tests: `tests/test_tidy.c`,
CLI cases `tidy-*`, and `fuzz_conf` checks that tidy keeps lines, tokens
and meaning and that a second tidy changes nothing.

### add

- NTP servers: when nothing in the file gives the subnet NTP servers (the
  subnet, its shared-network or the top of the file), the default is this
  machine's own address on the subnet; host names such as `pool.ntp.org`
  are accepted, with a warning that dhcpd looks them up when it starts.
- With more than one subnet, `add` lists them with their free addresses
  outside the ranges and asks which one (default: the device's current
  subnet); an address outside the chosen subnet is refused.
- This machine's own addresses are never suggested and are refused: in a
  file without `option routers`, the first free address could have been
  the server's own (`test_add.c`, `tests/test_local_ntp.sh`).
- Messages are split over lines; subnets are written as 192.168.10.0/24.
- The safe-saving code moved to `src/save.c`, shared with `tidy`.

## 0.5.0 (2026-11-17)

### New: dhcptool add

`doas dhcptool add [-DLy] [-f file] [-i address] [-l file] [-m mac]
[-n name]` adds a host to dhcpd.conf, asking one question at a time for
the MAC address, host name, fixed address, `option host-name` and
`option ntp-servers`. A refused answer is explained and asked again: a
MAC address or name already in the file, an address in no subnet, in a
dynamic range, already fixed, named in an option (the router, name
servers), leased to another device, or a network or broadcast address.

- Defaults: the name the device gives in its lease, the first free address
  outside the dynamic ranges, `option host-name` = the host name, no
  per-host NTP servers.
- `-L` picks the device from the active leases of devices without a host.
- `-y` takes the defaults and saves without asking; the restart is still
  asked.
- The block goes after the last host directly in the subnet, indented like
  it; nothing else in the file changes. The new file must read back
  without problems, give no check problem for the new host and pass
  `dhcpd -n`. It replaces the old one by rename(2); the old one is kept as
  `FILE.YYYY-MM-DD-HHMMSS.bak`. A file changed meanwhile is not
  overwritten; a file with problems is not changed.
- For `/etc/dhcpd.conf` it asks whether to run `rcctl restart dhcpd`; if
  dhcpd does not start, the old file is put back and dhcpd restarted.
- On OpenBSD each command now pledges its own promises; add unveils the
  configuration directory, the lease file, dhcpd and rcctl, then drops
  "unveil".

Tests: `tests/test_add.c` (every check, the suggestion, placement in many
layouts, each result read back), CLI cases that change a copy of the file
(`tests/run_cli.sh` now runs each case in a copy, feeds `stdin`, and
checks `expected.conf` and the backup), and `fuzz_conf` adds a host to
every file it can and checks the result reads back cleanly.

### Found while testing, before release

- Under unveil(2), access(2) on dhcpd failed, so `dhcpd -n` was skipped
  and a file dhcpd refuses could be saved. dhcpd is now looked for before
  unveil, and when it is installed only its success lets a file in
  (`tests/test_dhcpd.sh`, which fails without the fix).

## 0.4.0 (2026-11-16)

### New: dhcptool subnets

`dhcptool subnets [-cL] [-f file] [-l file]` shows, for each subnet in
dhcpd.conf, its usable addresses, fixed addresses, dynamic range, leased,
free and unused addresses and how much of the range is in use, with a total
row for each shared network; `-c` writes CSV. Abandoned leases and active
leases outside the ranges get their own columns when there are any. Counting
works for netmasks that are not prefixes too (tests in
`tests/test_subnets.c`).

### check

- New check: a shared network (or a subnet outside one) whose ranges are at
  least 90% in use; `-t percent` sets the threshold. The ranges of one
  shared network count together, as dhcpd hands out any of them.

### Other changes

- The dhcpd.conf reader also records the name and line of each
  `shared-network`, and reports one without a name.
- The commands share one way of reading their files.
- Manual: no HISTORY section; what changed from confparser, dhcpparser and
  leasels is in this file.

## 0.3.0 (2026-11-16)

### New: dhcptool check

`dhcptool check [-L] [-f file] [-l file]` finds mistakes in dhcpd.conf and
conflicts with the active leases, one `file:line: message` per problem and a
summary line; the exit status is 1 if it finds any. The checks follow what
OpenBSD dhcpd does (see `src/check.c`), each with tests in
`tests/test_check.c`:

- a fixed address given to two hosts with different hardware addresses;
- a host dhcpd never uses: an earlier host has the same hardware address and
  an address on the same network, or neither has a fixed address (hosts
  sharing a hardware address on different networks are fine);
- the same host name twice, ignoring case;
- a fixed address in no subnet, or on a subnet's network or broadcast
  address;
- a fixed address inside a dynamic range;
- a range not inside its subnet, which stops dhcpd from starting;
- a host with neither `hardware` nor `option dhcp-client-identifier`;
- an active lease on a fixed address to another hardware address;
- a host's hardware address with an active dynamic lease on the same network
  as its fixed address.

`-L` checks the configuration file alone.

### Other changes

- The dhcpd.conf reader also records subnets, their ranges, shared networks
  and `option dhcp-client-identifier` in host blocks. A malformed `subnet` or
  `range` statement is reported with its line number.
- The fuzz harness for dhcpd.conf also runs the checks, alone and with the
  input read as a lease file. Under UBSan it found `qsort()` called with a
  NULL array when there was nothing to report; fixed before release (caught
  by `tests/test_check` and the `empty.conf` seed under `make asan`).
- Manual: the headings of the commands showed nested brackets
  (`hosts [-ci [-f file]]`).

## 0.2.0 (2026-11-16)

leasels becomes **dhcptool**, with two commands: `dhcptool leases` (what
leasels did) and the new `dhcptool hosts`, a rewrite of the older program
`confparser` (now `src/conf.c`).

### Bugs in confparser, each with its regression test

- A statement longer than 255 bytes inside a host block overflowed a stack
  buffer (`test_long_statement`).
- A host block on one line was never closed: the next host's hardware and
  fixed-address went to it and the next host was lost
  (`test_one_line_host`, CLI cases `hosts-default` and `hosts-csv`).
- A statement on the line of the closing `}` was lost
  (`test_statement_before_brace`).
- A `}` in a comment or a string ended the host block
  (`test_braces_in_comments_and_strings`).
- A host block without its `}` at the end of the file was dropped without a
  message (`test_unclosed_host`).
- `-i` compared addresses in network byte order, so on little-endian
  machines 10.0.2.1 came before 10.0.1.5 (`test_address_order`, CLI case
  `hosts-by-address`).
- With `-i`, a host without a fixed-address made it exit with
  "Invalid IP address" (`test_address_order_without_address`, CLI case
  `hosts-by-address`).
- A fixed-address with several addresses was shown as empty
  (`test_several_addresses`, CLI case `hosts-csv`).
- Names were sorted by byte value, so `Zulu` came before `alpha`
  (`test_name_order`).
- Names longer than 60 bytes broke the table's alignment
  (`test_table_alignment`, CLI case `hosts-long-name`).
- Unknown options were taken as the file name, so the README's
  `confparser -t -i` tried to open a file called `-t` (CLI cases
  `hosts-readme-flags`, `hosts-extra-argument`).

### Changes from confparser

- The reader splits tokens as dhcpd does: host blocks inside `subnet`,
  `shared-network` and `group`, laid out over any number of lines, keywords
  in any case. A host that cannot be read is skipped with its line number,
  as are errors in the structure of the file, and the exit status is then 1.
- `hardware ethernet` may give an ethers(5) name, and `fixed-address` host
  names, as dhcpd allows; both are shown as written. `hardware ipsec-tunnel`
  is read too.
- The file is given with `-f`, not as an argument.
- Output: the table has the layout of `dhcptool leases`, without the box;
  MAC addresses are in lower case with two digits per byte; a dash marks a
  value the host does not give. CSV has the header `hostname,ip,mac` and RFC
  4180 quoting.
- Unit and CLI tests, a libFuzzer harness with seed inputs, and the same
  ASan, UBSan, analyser and manual checks as the lease reader.

### Changes to leases

- `leasels OPTIONS` is now `dhcptool leases OPTIONS`; the output is
  unchanged. `-V` moves to `dhcptool -V`. Messages start with `dhcptool:`.

## 0.1.0 (2026-11-16)

First version as leasels, a rewrite of the older program `dhcpparser`.

### Bugs in dhcpparser, each with its regression test

- A heap buffer overflow once more than 1,024 records were kept: the next
  record was written before the array grew (`test_many_records`).
- A record without a `uid` or `client-hostname` line made it read the
  closing `}` and the next `lease` line as fields: the next lease was lost and
  uninitialised memory was printed (`test_optional_lines`, CLI case
  `no-uid`).
- With `-s -N`, a renewal was counted against the address added last, not
  its own (`test_stats_per_address`, CLI case `stats-renewal`).
- It filtered by state before removing duplicates, so a released lease still
  showed as active from its older record (`test_latest_record_wins`, CLI
  case `released`).
- Addresses were sorted as strings: 10.0.0.10 came before 10.0.0.2
  (`test_numeric_order`).
- Unparseable times were read as the year 1900, so the lease showed as
  expired (`test_times`, CLI case `bad-record`).
- Host names were printed as the client sent them: commas and quotes broke
  the CSV (`test_output_encoding`, CLI case `client-chosen-names`).
- `-c` or `-s` turned off the default `-F -N`; `-F` and `-E` together were
  accepted (CLI cases `csv`, `conflicting-states`).

### Other changes

- The reader follows dhcpd's `write_lease()`: statements in any order, all
  but `starts` and `ends` optional, unknown statements reported. A record
  that cannot be read is skipped with its line number, and the exit status
  is 1.
- Output: a State column (active, expired, abandoned); times as
  `YYYY-MM-DD HH:MM:SS` UTC; CSV with a header line, RFC 4180 quoting and
  ISO 8601 times; host names shown in `vis(1)` style.
- New `-A` (every state), `-H` (every record) and `-V`; `-N` is gone, since
  showing only the last record for each address is now the default.
- `-c` also applies to `-s`.
- `pledge("stdio")` on OpenBSD once the file is open.
- Unit tests, CLI tests, two libFuzzer harnesses with seed inputs, ASan and
  UBSan builds, the clang static analyser and `mandoc -Tlint`.
