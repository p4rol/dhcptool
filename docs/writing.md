# Writing

The rules for the text people read: the README, the manual, the help and the
messages. They are taken from ASD-STE100 (Simplified Technical English): its
writing rules, not its dictionary. In place of the dictionary, dhcptool has
the glossary below. `tests/test_docs.sh` holds the text to the rules, as
[Checks](#checks) says.

## Where the rules apply

| Rule                                   | README | Manual | Help and messages | CHANGELOG   |
|----------------------------------------|--------|--------|-------------------|-------------|
| One word, one meaning                  | yes    | yes    | yes               | new entries |
| One instruction per step, as a command | yes    | yes    |                   |             |
| Steps of at most 20 words              | yes    |        |                   |             |
| Sentences of at most 25 words          | yes    | yes    | later             | new entries |
| At most three nouns in a row           | yes    | yes    | yes               | new entries |

The descriptions in `dhcptool.fish`, which fish shows beside each
completion, count as help.
The manual has no numbered steps, and at most 2300 words of prose. It says
what each command does and how to use it; how the code works is in
[development.md](development.md). The messages keep to the word rules now.
Their sentences are shortened as they are rewritten.
The rules do not apply to the documents in `docs/`, code comments,
identifiers or test names, where precision comes first. Old CHANGELOG
entries stay as they were written.

## The rules

- **One word, one meaning.** Each term in the [glossary](#glossary) has one
  meaning, and each meaning has one term. A new term goes into the glossary
  in the same change. A word that was given up goes into
  [Retired words](#retired-words).
- **Steps.** A numbered step gives one instruction, as a command ("Run
  `make`."), in at most 20 words. A condition comes first ("If dhcpd does
  not start, ...").
- **Sentences.** A sentence has at most 25 words. Split at "and", "so" or ";"
  when the parts are separate facts.
- **Nouns.** At most three nouns in a row.
- **Voice.** Say who does what: "`add` keeps the old file", not "the old
  file is kept".
- **Spelling.** UK spelling in everything people read. Names that cannot
  change, such as `use-host-decl-names`, stay as they are.

## Glossary

| Term          | Meaning                                                                    |
|---------------|----------------------------------------------------------------------------|
| host          | A `host` declaration in dhcpd.conf: a client dhcpd knows by its MAC address. |
| host block    | The lines of one host in the file, from `host NAME {` to its `}`.          |
| client        | Anything on the network that asks dhcpd for an address.                    |
| machine       | The computer dhcptool runs on, as in "this machine's own address".         |
| lease         | A record in `dhcpd.leases`: an address dhcpd gave a client, until a time.  |
| active lease  | A lease that has not ended.                                                |
| subnet        | A `subnet` block of dhcpd.conf.                                            |
| dynamic range | The addresses of a subnet's `range` statements, which dhcpd leases to any client. |
| fixed address | The address in a host's `fixed-address`, which only that host gets.        |
| problem       | Something in the file that dhcptool cannot read, or that `check` reports.  |
| backup        | The old file, kept as `dhcpd.conf.YYYY-MM-DD-HHMMSS.bak`.                  |
| restart       | `rcctl restart dhcpd`. dhcpd reads its file only when it starts.           |
| netboot       | A client netboots when it starts from a boot file that it fetches over the network. |
| boot file     | The file in a host's `filename`, which its client fetches with TFTP.       |
| boot server   | The address in `next-server`, where the client fetches its boot file.      |
| completion    | A word that the fish shell offers when you press Tab: a command, an option, a host name or a file. |

## Retired words

Matched without regard to case, in the README, the manual and the code's
string literals. Comments, identifiers and the documents in `docs/` may
keep them.

| Retired            | Use    | Why                                           |
|--------------------|--------|-----------------------------------------------|
| `host entry`       | host   | A second name for a host.                     |
| `host declaration` | host   | dhcpd.conf(5)'s name; dhcptool says host.     |
| `device`           | client | A second name for a client.                   |

## Checks

`tests/test_docs.sh`, which `make test` runs, checks that:

- the README's sentences have at most 25 words, and its numbered steps are
  one sentence of at most 20 words (`tests/sentence_check.awk`, given the
  README's prose by `tests/md_prose.awk`);
- the manual's sentences have at most 25 words, and its prose at most 2300
  words (`tests/sentence_check.awk`, given the prose of the manual as
  `mandoc` shows it by `tests/man_prose.awk`);
- the retired words above stay out of the README, the manual, the code's
  string literals and the descriptions in `dhcptool.fish`, with the manual
  read as `mandoc` shows it, so that a phrase split over two lines of its
  source still counts;
- every command of the program is in the README's table of commands;
- the files the README and these documents name exist, and their links work;
- the README, the manual and `dhcptool.fish` use UK spelling;
- the limit in this document is the limit the check uses.
