# gui

start it with `archvital` or `archvital gui`, or from your app launcher.

## pages

`ctrl+1` to `ctrl+9` and `ctrl+0` (settings) switch between them.

| page | what's on it |
|---|---|
| overview | cpu, memory, gpu, disk, network, uptime, load, host and kernel |
| cpu | total and per core usage, clocks, temperatures. `Graphs` switches the core list to one graph per core |
| memory | ram, swap, history, top consumers |
| gpu | temperature, fan, power, clocks, vram, as far as your driver reports them |
| disks | filesystems, read and write rates, nvme temperature |
| network | interfaces, addresses, rates and totals |
| connections | tcp and udp sockets with state, pid and process. filter box and `Listening only` |
| tasks | the task manager |
| diagnostics | health checks and a report to copy |
| settings | colors, visible pages, terminal style |

other users' sockets show no owner unless you run as root.

## tasks

sortable table, filter by name or pid, `Kernel Threads` checkbox, `Tree View`.

* double click for details: state, parent, threads, nice, memory, open files, executable, working directory, command line
* right click to terminate, kill, suspend, resume, renice, end a process tree or copy the pid

| key | does |
|---|---|
| `enter` | details |
| `del` | terminate (SIGTERM) |
| `shift+del` | kill (SIGKILL) |
| `ctrl+f` | jump to the filter |
| `space` | pause updates |

signals check the process start time, so if the pid got reused in the meantime nothing gets hit.

raising priority (a lower nice value) and touching other users' processes normally needs root.

## warnings

toasts pop up when the cpu package hits 80 C (critical at 95 C) or a filesystem is at 85 percent or more.

## settings

remembered between runs: window geometry, collapsed sidebar, last page, colors (per style), terminal style, hidden pages, core graphs.
