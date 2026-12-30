# cli

same binary as the window. commands don't need a display, so they work over ssh and on a tty.

```bash
archvital <command> [options]
```

without a command (or with `gui`) the window opens.

## commands

| command | shows |
|---|---|
| `overview` | system summary |
| `cpu` | usage, temperature and clock per cpu |
| `mem` | memory and swap |
| `gpu` | gpu sensors |
| `disk` | filesystems and disk io |
| `net` | interfaces and rates |
| `connections` | open tcp and udp sockets |
| `processes`, `ps` | process list |
| `process <pid>`, `info` | one process in detail |
| `kill <pid[:ticks]>...` | send a signal |
| `diagnostics`, `diag` | health checks |
| `top` | live process view |
| `help [command]` | help |
| `version` | version number |
| `gui` | the window |

## global options

| option | meaning |
|---|---|
| `--json` | machine readable output |
| `--color auto\|always\|never` | default `auto`. `NO_COLOR` is honoured in auto |
| `--no-color` | same as `--color never` |
| `--interval <ms>` | time between the two samples used for rates, default 500, from `50ms` to `60s` |
| `-h`, `--help` | help |
| `-V`, `--version` | version |

## connections

```bash
archvital connections -l
archvital connections -f firefox --proto tcp
```

* `-l`, `--listening`: only listening sockets
* `-f`, `--filter <text>`: match address, port, state, pid or process
* `--proto tcp|udp|tcp6|udp6`: `tcp` and `udp` include their ipv6 sockets

owners of other users' sockets are only visible to root.

## processes

```bash
archvital ps -s mem -n 10
archvital ps -u "$USER" -t
```

* `-s`, `--sort cpu|mem|pid|name|user|gpu` (default `cpu`)
* `-r`, `--reverse`
* `-n`, `--limit <n>`
* `-f`, `--filter <text>`: name or pid
* `-u`, `--user <name or uid>`
* `-k`, `--kernel`: include kernel threads
* `-t`, `--tree`

## process and kill

`process` prints an identity, `PID:STARTTICKS`. pass it to `kill` and the signal only goes out if it is still the same process.

```bash
archvital process 1234
archvital kill 1234:5678
archvital kill -s KILL 1234
```

`-s`, `--signal` takes a name or number, default `TERM`. there is no confirmation prompt.

## diagnostics

`--strict` makes warnings count as failure too. without it only errors give exit status 1.

## top

```bash
archvital top -d 1
```

* `-d`, `--delay <seconds>`: between frames, default 2
* `-n`, `--iterations <n>`: stop after n frames
* also `-s`, `-r`, `-f`, `-u`, `-k`

keys: `q` quit, `c` cpu, `m` memory, `p` pid, `n` name.

without a terminal it prints one plain frame. with `--json` it prints one object per frame.

## json

one line per document:

```json
{"schema":1,"command":"mem","data":{}}
```

`data` depends on the command. readings that aren't available are `null`.

```bash
archvital ps --json -n 5 | jq -r '.data[].name'
```

## exit codes

| code | meaning |
|---|---|
| 0 | ok |
| 1 | error (also: diagnostics found a problem) |
| 2 | usage |
| 3 | no such process, or the identity doesn't match |
| 4 | not permitted |

## what the cli doesn't do

no per process network numbers: the cli never starts `nethogs`, that column lives in the window.
