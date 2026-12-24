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
# fish completions for dhcptool(1). make install puts this file in
# /usr/local/share/fish/vendor_completions.d, where fish finds the
# completions of the programs it does not come with. It needs fish 3.7 or
# later, for commandline -x.
#
# tests/test_fish.sh checks that each command and each option of the
# program is here, and tries the completions with fish if it is installed.

# The options of each command: its getopt(3) string in src/cmd_*.c,
# without the leading ":". A letter before a ":" takes a value.
function __dhcptool_optstring
    switch $argv[1]
        case add
            echo DLf:hi:l:m:n:y
        case check
            echo LT:f:hl:t:
        case export
            echo f:h
        case hosts
            echo bcf:hi
        case leases
            echo AEFHcf:hs
        case netboot
            echo Df:hs:y
        case remove
            echo Df:hl:y
        case subnets
            echo Lcf:hl:
        case tidy
            echo Df:hny
    end
end

# Reads the words before the cursor as dhcptool and getopt(3) do. Prints,
# one a line: the command, the file given with -f, "yes" while options can
# still come, the number of arguments after the options, then each of them.
function __dhcptool_parse
    set -l words (commandline -xpc)
    set -l command $words[2]
    set -l file
    set -l options yes
    set -l args
    set -l optstring (string split '' -- (__dhcptool_optstring $command))
    set -l i 3
    while test $i -le (count $words)
        set -l word $words[$i]
        set i (math $i + 1)
        if test $options = no
            set -a args $word
        else if test "$word" = --
            set options no
        else if test "$word" = -; or not string match -q -- '-*' $word
            # getopt(3) stops at the first word that is not an option
            # (fish 4 has no "?" wildcard, so "-?*" would match nothing)
            set options no
            set -a args $word
        else
            # A word of options, such as -yf: a letter that takes a value
            # takes the rest of the word, or else the next word
            set -l letters (string split '' -- (string sub -s 2 -- $word))
            for j in (seq (count $letters))
                set -l k (contains -i -- $letters[$j] $optstring)
                test -n "$k" -a "$letters[$j]" != ":"; or continue
                set -l next $optstring[(math $k + 1)]
                test "$next" = ":"; or continue
                set -l value (string sub -s (math $j + 2) -- $word)
                if test -z "$value"
                    set value $words[$i]
                    set i (math $i + 1)
                end
                test $letters[$j] = f; and set file $value
                break
            end
        end
    end
    printf '%s\n' "$command" "$file" $options (count $args) $args
end

# True when no command is given yet.
function __dhcptool_needs_command
    test (count (commandline -xpc)) -eq 1
end

# True when the command is one of those given, and options can still come.
function __dhcptool_using
    set -l p (__dhcptool_parse)
    contains -- "$p[1]" $argv; and test "$p[3]" = yes
end

# True when the command is the first argument, and the number of arguments
# after its options is the second.
function __dhcptool_args
    set -l p (__dhcptool_parse)
    test "$p[1]" = $argv[1]; and test "$p[4]" = $argv[2]
end

# The hosts of the file, one a line as "NAME<tab>ADDRESS". A name in
# quotes is left out: dhcpd takes no such name.
function __dhcptool_hosts
    set -l p (__dhcptool_parse)
    set -l file
    test -n "$p[2]"; and set file -f $p[2]
    set -l lines (command dhcptool hosts -c $file 2>/dev/null)
    set -e lines[1]
    string replace -rf -- '^([^",]+),([^",]*),.*' '$1\t$2' $lines
end

# What netboot takes after the host: off, or a boot file that a host of
# the file already has.
function __dhcptool_boot_files
    printf '%s\t%s\n' off 'take the boot file and boot server away'
    set -l p (__dhcptool_parse)
    set -l file
    test -n "$p[2]"; and set file -f $p[2]
    set -l lines (command dhcptool hosts -b -c $file 2>/dev/null)
    set -e lines[1]
    set -l seen
    for line in $lines
        set -l f (string split -- , $line)
        test (count $f) -eq 5; or continue
        string match -q -- '*"*' $line; and continue
        contains -- $f[4] $seen; and continue
        set -a seen $f[4]
        printf '%s\t%s\n' $f[4] "boot file of $f[1]"
    end
end

complete -c dhcptool -f

# Before the command
complete -c dhcptool -n __dhcptool_needs_command -s h -d 'show the help'
complete -c dhcptool -n __dhcptool_needs_command -s V -d 'show the version'

# The commands
complete -c dhcptool -n __dhcptool_needs_command -a add -d 'add a host, asking for its details'
complete -c dhcptool -n __dhcptool_needs_command -a check -d 'find mistakes, and conflicts with the active leases'
complete -c dhcptool -n __dhcptool_needs_command -a export -d 'write the hosts for other tools'
complete -c dhcptool -n __dhcptool_needs_command -a hosts -d 'list the hosts'
complete -c dhcptool -n __dhcptool_needs_command -a leases -d 'list the leases'
complete -c dhcptool -n __dhcptool_needs_command -a netboot -d 'give a host a boot file, or take it away'
complete -c dhcptool -n __dhcptool_needs_command -a remove -d 'remove a host'
complete -c dhcptool -n __dhcptool_needs_command -a subnets -d 'show how full each subnet is'
complete -c dhcptool -n __dhcptool_needs_command -a tidy -d 'indent the file evenly'

# The arguments after the options
complete -c dhcptool -n '__dhcptool_args remove 0' -a '(__dhcptool_hosts)'
complete -c dhcptool -n '__dhcptool_args netboot 0' -a '(__dhcptool_hosts)'
complete -c dhcptool -n '__dhcptool_args netboot 1' -a '(__dhcptool_boot_files)'
complete -c dhcptool -n '__dhcptool_args export 0' -a hosts -d 'the hosts with a fixed address, as hosts(5) lines'
complete -c dhcptool -n '__dhcptool_args export 0' -a netboot -d 'the hosts that netboot, one line each'

# The options of the commands
complete -c dhcptool -n '__dhcptool_using add check export hosts leases netboot remove subnets tidy' -s h -d 'show this help'
complete -c dhcptool -n '__dhcptool_using add netboot remove tidy' -s D -d 'do not test the new file with dhcpd -n'
complete -c dhcptool -n '__dhcptool_using add netboot remove tidy' -s f -r -F -d 'change this file, not /etc/dhcpd.conf'
complete -c dhcptool -n '__dhcptool_using check export hosts subnets' -s f -r -F -d 'read this file, not /etc/dhcpd.conf'
complete -c dhcptool -n '__dhcptool_using add check remove subnets' -s l -r -F -d 'read the leases from this file'
complete -c dhcptool -n '__dhcptool_using check subnets' -s L -d 'do not read a lease file'
complete -c dhcptool -n '__dhcptool_using hosts leases subnets' -s c -d 'write CSV, not a table'

complete -c dhcptool -n '__dhcptool_using add' -s L -d 'choose the host from the active leases'
complete -c dhcptool -n '__dhcptool_using add' -s y -d 'take the default answers, and add it without asking'
complete -c dhcptool -n '__dhcptool_using add' -s i -x -d 'its fixed address'
complete -c dhcptool -n '__dhcptool_using add' -s m -x -d 'its MAC address'
complete -c dhcptool -n '__dhcptool_using add' -s n -x -d 'its host name'

complete -c dhcptool -n '__dhcptool_using check' -s T -x -a '(__fish_complete_directories)' -d 'the directory tftpd serves: check the boot files'
complete -c dhcptool -n '__dhcptool_using check' -s t -x -d 'report ranges at least this full, in percent'

complete -c dhcptool -n '__dhcptool_using hosts' -s b -d 'only the hosts that netboot'
complete -c dhcptool -n '__dhcptool_using hosts' -s i -d 'sort by IP address, not host name'

complete -c dhcptool -n '__dhcptool_using leases' -s A -d 'leases in every state'
complete -c dhcptool -n '__dhcptool_using leases' -s E -d 'only expired and abandoned leases'
complete -c dhcptool -n '__dhcptool_using leases' -s F -d 'only active leases (the default, except with -s)'
complete -c dhcptool -n '__dhcptool_using leases' -s H -d 'every record of an address, not only the latest'
complete -c dhcptool -n '__dhcptool_using leases' -s s -d 'count the records and leased time of each address'
complete -c dhcptool -n '__dhcptool_using leases' -s f -r -F -d 'read this file, not /var/db/dhcpd.leases'

complete -c dhcptool -n '__dhcptool_using netboot' -s y -d 'take the default answers, and save without asking'
complete -c dhcptool -n '__dhcptool_using netboot' -s s -x -d 'the boot server (next-server)'

complete -c dhcptool -n '__dhcptool_using remove' -s y -d 'remove it without asking'

complete -c dhcptool -n '__dhcptool_using tidy' -s n -d 'only show what would change'
complete -c dhcptool -n '__dhcptool_using tidy' -s y -d 'save without asking'
