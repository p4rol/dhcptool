# Security

## Reporting a vulnerability

Please report a vulnerability privately: on GitHub, open the repository's
Security tab and choose "Report a vulnerability". Do not open a public
issue for it. Say which version you used (`dhcptool -V`), what you did,
and what happened.

## Supported versions

Only the latest release gets security fixes.

## What dhcptool can do

dhcptool is not setuid. The commands that only read work as any user that
can read the files. `add`, `netboot`, `remove` and `tidy` change
`/etc/dhcpd.conf`, so they usually run as root with doas(1).

Each command limits itself with pledge(2) as it starts. No command can
open a network connection. `add` and `netboot` can also read the addresses
of this machine's interfaces.

- The commands that only read can read files, but cannot write a file or
  run a program. With `-T`, `check` opens its two files, then unveil(2)
  hides everything but the TFTP directory.
- Before a command that changes the file reads it, unveil(2) hides
  everything but the directory of that file and, if the command uses it,
  the leases file. The only programs it can run are `dhcpd`, to test the
  new file, and `rcctl`.

A command that changes the file shows the change and asks first, unless
you give `-y`. It tests the new file with `dhcpd -n`, and keeps the old
file as a backup. dhcptool never deletes a backup.
