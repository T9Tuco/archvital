<p align="center"><img src="docs/screenshots/banner.png" alt="archvital" width="720"></p>

# archvital

A system monitor and task manager for Linux, built with C++20 and Qt6. One binary: a window for your desktop and a command line for ssh and the tty.

[Install](#install) · [Quick start](#quick-start) · [Command line](#command-line) · [Screenshots](#screenshots) · [Troubleshooting](#troubleshooting) · [Wiki](docs/wiki/Home.md) · [Report a bug](https://github.com/T9Tuco/archvital/issues)

[![Release](https://img.shields.io/github/v/release/T9Tuco/archvital?label=release)](https://github.com/T9Tuco/archvital/releases/latest)
[![Build](https://github.com/T9Tuco/archvital/actions/workflows/release.yml/badge.svg)](https://github.com/T9Tuco/archvital/actions/workflows/release.yml)
[![AUR](https://img.shields.io/aur/version/archvital?label=AUR)](https://aur.archlinux.org/packages/archvital)
[![AUR git](https://img.shields.io/aur/version/archvital-git?label=AUR%20git)](https://aur.archlinux.org/packages/archvital-git)
[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

<p align="center"><img src="docs/screenshots/overview.png" alt="overview page in terminal style" width="800"></p>

It reads straight from `/proc` and `/sys`, so there is no daemon, no database and no monitoring framework underneath.

> [!NOTE]
> The command line, the connections page, the terminal style and the newer task manager features are on `main`. You get them with the one liner or `archvital-git`. The tagged release 1.4.1 does not have them yet.

## Features

- **Ten pages:** overview, CPU, memory, GPU, disks, network, connections, tasks, diagnostics, settings
- **Task manager:** filter, tree view, process details, terminate, kill, suspend, renice, end a whole process tree
- **Safe signals:** the process start time is checked first, so a reused PID is never hit
- **Command line:** the same data in your shell, with `--json` for scripts and a live `top` view
- **Diagnostics:** failed systemd units, journal errors, temperatures, disks, swap, zombies and uptime in one report
- **Two looks:** rounded classic style, or a monospace terminal style that fits next to a tiling window manager

## Install

**Requirements:** x86_64 Linux with `qt6-base`. It is built for and tested on Arch.

Copy, paste, done:

```sh
curl -fsSL https://raw.githubusercontent.com/T9Tuco/archvital/main/install.sh | bash
```

The script downloads the latest build of `main` and uses `sudo` to install the binary, the desktop entry and the icon. It does not install dependencies. You can [read it first](install.sh).

On Arch you can use the AUR instead:

```sh
yay -S archvital        # newest tagged release
yay -S archvital-git    # latest commit on main
```

<details>
<summary><b>Build from source</b></summary>

Needs `cmake` 3.20 or newer and a C++20 compiler.

```sh
sudo pacman -S --needed git qt6-base cmake gcc make
git clone https://github.com/T9Tuco/archvital.git
cd archvital
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
sudo cmake --install build
```

</details>

<details>
<summary><b>Update and uninstall</b></summary>

Update by running the one liner again, or through your AUR helper.

```sh
# installed with the one liner
sudo rm /usr/local/bin/archvital /usr/share/applications/archvital.desktop /usr/share/pixmaps/archvital.svg

# installed from the AUR
yay -R archvital    # or archvital-git
```

Settings stay in `~/.config/archvital/`.

</details>

Optional packages:

| Package | Adds |
|---|---|
| `nethogs` | network usage per process in the window ([setup](docs/wiki/Troubleshooting.md)) |
| `nvidia-utils` | NVIDIA GPU readings through `nvidia-smi` |
| `ttf-jetbrains-mono-nerd` | the font of the terminal style |

## Quick start

```sh
archvital              # open the window
archvital overview     # or read the machine from your shell
```

| Key | Does |
|---|---|
| `Ctrl+1` … `Ctrl+9`, `Ctrl+0` | jump to a page |
| `Enter` | process details |
| `Del` | terminate (SIGTERM) |
| `Shift+Del` | kill (SIGKILL) |
| `Ctrl+F` | filter the process list |
| `Space` | pause the process list |

Killing asks for confirmation in the window. Right click a process for everything else.

## Command line

```text
$ archvital overview
Host:    lunix
Kernel:  6.18.68-1-lts
Uptime:  8h 31m
Load:    1.57 1.17 1.25
CPU:     6.9%  33.0 C  (12th Gen Intel(R) Core(TM) i5-12400F)
Memory:  8.1 GiB / 31.2 GiB  (26.0%)
Swap:    none
GPU:     amdgpu  57.0 C
Network: down 9.2 KiB/s  up 2.6 KiB/s
Disk /:  447.2 GiB / 937.3 GiB  (50.0%)
```

| Command | Shows |
|---|---|
| `overview` | system summary |
| `cpu`, `mem`, `gpu`, `disk`, `net` | one subsystem in detail |
| `connections` | open TCP and UDP sockets (`-l` for listening only) |
| `ps` | process list, sortable and filterable, `-t` for a tree |
| `process <pid>` | one process, including its `PID:STARTTICKS` identity |
| `kill <pid[:ticks]>` | send a signal, **without** asking first |
| `diagnostics` | health checks |
| `top` | live view, `q` quits |

```sh
archvital ps -s mem -n 10                       # ten biggest memory users
archvital ps --json -n 5 | jq -r '.data[].name' # use it in scripts
```

Exit status: `0` ok, `1` error, `2` usage, `3` no such process, `4` not permitted. All options are in the [CLI reference](docs/wiki/CLI.md).

## Screenshots

Terminal style, switched on under `settings → appearance`. It applies instantly.

| CPU | Memory |
|---|---|
| ![cpu page with per core bars](docs/screenshots/cpu.png) | ![memory page with top consumers](docs/screenshots/memory.png) |
| **Tasks** | **Settings** |
| ![task manager filtered for systemd](docs/screenshots/tasks.png) | ![settings page with style switch and colors](docs/screenshots/settings.png) |

<details>
<summary><b>Boot screen and classic style</b></summary>

The terminal style starts with a short boot screen. Any key or click skips it.

![boot screen with a segmented loading bar](docs/screenshots/boot.png)

Classic style is the default:

![classic style overview](docs/screenshots/classic.png)

</details>

## Troubleshooting

| Problem | Try |
|---|---|
| `archvital cpu` opens the window | your build predates the command line. Check `which -a archvital` and reinstall |
| "no display found" | you are on ssh or a tty, use the [commands](#command-line) |
| network column shows `—` | install `nethogs` and give it capture rights, see [troubleshooting](docs/wiki/Troubleshooting.md) |
| GPU shows nothing | supported are amdgpu, i915 and NVIDIA with `nvidia-smi` |
| "not permitted" on kill or renice | the process belongs to someone else, or you are raising its priority. Both need root |
| owner of a socket is `-` | it belongs to another user, only root can see it |

More in the [troubleshooting page](docs/wiki/Troubleshooting.md).

## How it works

A worker thread samples the kernel interfaces and hands the results to the pages. The command line uses the same collection code, so both show the same numbers. Signals go through `pidfd`, after comparing the process start time.

| Path | Role |
|---|---|
| [`src/core`](src/core) | data collection, shared by window and command line |
| [`src/cli`](src/cli) | commands, output, `top` |
| [`src/sections`](src/sections) | the pages |
| [`src/ui`](src/ui) | sidebar, cards, graphs, dialogs |
| [`tests`](tests) | command line smoke test |

```sh
ctest --test-dir build --output-on-failure
```

## Documentation

| Page | Contents |
|---|---|
| [Installation](docs/wiki/Installation.md) | every way to install, update and remove |
| [GUI](docs/wiki/GUI.md) | pages, keys, warnings, settings |
| [CLI](docs/wiki/CLI.md) | every command, option and exit code |
| [Terminal style](docs/wiki/Terminal-Style.md) | the second look |
| [Building](docs/wiki/Building.md) | build, test, releases |
| [Troubleshooting](docs/wiki/Troubleshooting.md) | common problems |

## Contributing

Bug reports and small, focused pull requests are welcome. Include your version (`archvital --version`), distribution and GPU driver, and remove hostnames or addresses from anything you paste.

## License

MIT, see [LICENSE](LICENSE).
