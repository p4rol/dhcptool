# dhcptool

dhcptool adds, lists, checks and removes the hosts of OpenBSD's `dhcpd(8)` in
`/etc/dhcpd.conf`, and gives them boot files to netboot. It also shows the
leases in `/var/db/dhcpd.leases`, and writes the hosts as `hosts(5)` lines
for other tools.

A command that changes the file keeps the old one as
`dhcpd.conf.YYYY-MM-DD-HHMMSS.bak`. dhcptool never deletes these backups.
The manual, `dhcptool(1)`, gives every option and rule.

![dhcptool check, hosts and subnets on a made-up dhcpd.conf](docs/images/overview.svg)

![dhcptool add -L adds a host from the lease of a client](docs/images/add.svg)

## Commands

| Command        | What it does                                                         | Changes the file |
|----------------|----------------------------------------------------------------------|------------------|
| `add`          | Adds a host. It asks for each value and suggests a free address.     | yes              |
| `check`        | Finds mistakes in the file, and conflicts with the active leases.    | no               |
| `export hosts` | Writes the hosts with a fixed address as `hosts(5)` lines.            | no               |
| `export netboot` | Writes the hosts that netboot, one line each, for scripts.         | no               |
| `hosts`        | Lists the hosts, or with `-b` the hosts that netboot.                | no               |
| `leases`       | Lists the leases, or counts them for each address.                   | no               |
| `netboot`      | Gives a host a boot file and a boot server, or takes them away.      | yes              |
| `remove`       | Removes a host, and the comments that go with it.                    | yes              |
| `subnets`      | Shows the size of each subnet and how full its dynamic range is.     | no               |
| `tidy`         | Indents the file evenly. Only blanks change.                         | yes              |

Before `add`, `netboot`, `remove` or `tidy` saves the file:

- It shows the change and asks.
- It reads the new file back, which must have no problems.
- It tests the new file with `dhcpd -n`.
- It keeps the old file as a backup.

`add`, `netboot` and `remove` then offer to restart dhcpd. If dhcpd does not
start, they put the old file back.

## Examples

`add -L` takes the client's MAC address and name from its lease:

```
$ doas dhcptool add -L
Active leases of clients without a host:

    1  192.168.10.104   3c:22:fb:12:34:56  until 2026-11-17 15:03:54 UTC  Kitchen iPad

Which lease, 1 to 1: 1
Host name [kitchen-ipad]:
IP address [192.168.10.52]:
Name the client is told (option host-name; - for none) [kitchen-ipad]:
NTP servers for this host only (option ntp-servers; the subnet gives its own) [none]:

It goes in subnet 192.168.10.0/24 (line 2),
after host printer (line 30), at line 35:

        host kitchen-ipad {
                hardware ethernet 3c:22:fb:12:34:56;
                fixed-address 192.168.10.52;
                option host-name "kitchen-ipad";
        }

Add it to /etc/dhcpd.conf? [y/N]: y

Added host kitchen-ipad (3c:22:fb:12:34:56) to /etc/dhcpd.conf.
The previous version is /etc/dhcpd.conf.2026-11-17-151200.bak.
...
Restart it now with rcctl restart dhcpd? [y/N]: y
dhcpd(ok)
dhcpd(ok)
dhcpd is running with the new host.
```

`check` gives one line for each problem:

```
$ dhcptool check
/etc/dhcpd.conf:7: host printer: fixed-address 192.168.10.10 is also that of host nas (line 5)
/etc/dhcpd.conf:8: host camera: fixed-address 192.168.10.150 is inside the range 192.168.10.100-192.168.10.200 (line 2), so dhcpd may lease it to another client
8 hosts, 1 subnet, 2 active leases: 2 problems found
```

`hosts` and `subnets` show the file at a glance:

```
$ dhcptool hosts
Hostname     IP address     MAC address
mini-1       192.168.10.4   00:00:5e:00:53:01
pi           192.168.10.2   00:00:5e:00:53:06
pixel-01     192.168.10.9   00:00:5e:00:53:94

$ dhcptool subnets
Subnet           Size  Fixed  Range  Leased  Free  Used  Unused
192.168.10.0/24   254     12    101       3    98    2%     141
```

## Netboot

A client netboots when dhcpd gives it a boot file, which the client fetches
with TFTP from a boot server. `netboot` writes both into one host block, as
`filename` and `next-server`. Other clients get no boot file, so they never
start from the network by mistake.

```
$ doas dhcptool netboot -s 192.168.10.1 newbox bios/auto_install
$ dhcptool hosts -b
Hostname  IP address     MAC address        Boot file          Boot server
newbox    192.168.10.52  02:00:00:4e:42:01  bios/auto_install  192.168.10.1
$ dhcptool check -T /tftpboot
$ doas dhcptool netboot newbox off
```

The default boot server is this machine's own address on the subnet of the
host. `check` reports a `filename` outside a host block, as it reaches every
client there. With `-T`, `check` also finds boot files that are not in the
directory that `tftpd(8)` serves.

## With unboundtool

dhcptool knows DHCP and nothing about DNS.
[unboundtool](https://github.com/p4rol/unboundtool) knows unbound and nothing
about DHCP. A pipe joins them:

```
$ dhcptool export hosts
192.168.10.2	pi
192.168.10.9	pixel-01
$ dhcptool export hosts | doas unboundtool import
```

Each line has a host's fixed address and the name dhcpd gives the client in
`option host-name`. Hosts that `export` leaves out are listed on standard
error. If the file has problems, `export` writes nothing at all. A reader
then never takes a short list for the full one.

## Build and install

1. Run `make`.
2. Run `make test`.
3. Run `doas make install`.

The program goes in `/usr/local/bin` and the manual in `/usr/local/man`.
The completions for the fish shell go in
`/usr/local/share/fish/vendor_completions.d`. With them, Tab in fish completes
the commands, the options and the names of hosts, also after `doas`.
dhcptool is plain C11, and its makefile works with BSD make and GNU make. It
is tested on OpenBSD 8.0. On OpenBSD, each command uses `pledge(2)` to keep
only the rights it needs.

## Development

`make test` runs the unit tests, the CLI cases, the `dhcpd -n` tests, the
fish completions, the document checks and the fuzz inputs. `make lint-man`
checks the manual. Every
bug fix comes with a test that fails without it.

[docs/development.md](docs/development.md) describes the tests, how
dhcptool reads the two files, and the release checks.
[docs/writing.md](docs/writing.md) gives the rules for the text that people
read. [CHANGELOG.md](CHANGELOG.md) lists the changes in each release.

dhcptool replaces two older programs. `confparser` became
`dhcptool hosts`, and `dhcpparser` became `dhcptool leases`.

## Bugs

Report bugs in [GitHub Issues](https://github.com/p4rol/dhcptool/issues).
Report a vulnerability privately, as [SECURITY.md](SECURITY.md) describes.

## Licence

dhcptool is free software under the ISC licence, the licence OpenBSD
prefers for new code: see [LICENSE](LICENSE). Each source file has the
same notice, and `make test` checks that it does.
