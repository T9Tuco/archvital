# archvital

[![GitHub Release](https://img.shields.io/github/v/release/T9Tuco/archvital?label=latest%20release&color=4f8ef7)](https://github.com/T9Tuco/archvital/releases/latest)
[![AUR Version](https://img.shields.io/aur/version/archvital?label=AUR%20stable&color=4f8ef7)](https://aur.archlinux.org/packages/archvital)
[![AUR Version](https://img.shields.io/aur/version/archvital-git?label=AUR%20git&color=6ea8fe)](https://aur.archlinux.org/packages/archvital-git)

hi, i'm tuco. this is archvital, a system monitor for linux, window and command line, that i built because i wanted something between "ancient terminal table" and "visual cockpit with forty gauges".

if you're here, you're probably one of these:

* an arch user deciding if this replaces btop/htop or just sits next to them
* someone who found it on aur and wants to see the source before installing
* a recruiter trying to figure out if i'm serious (im not)
* me, checking if the latest release actually builds

## what is this place?

it's a qt6/c++20 app that watches your machine and tries to stay calm about it. just the numbers you actually look at:

* `overview` for the important stuff at a glance
* dedicated pages for `cpu` (with per core graphs behind the `Graphs` button), `memory`, `gpu`, `disks` and `network`
* `connections` lists open tcp and udp sockets and who owns them
* `tasks` is the task manager: filter, tree view, details on double click, terminate, kill, end a whole tree, renice. per process network and gpu columns too
* `diagnostics` runs a few health checks (failed systemd units, journal errors, temps, disks, swap, zombies, uptime) and gives you a report to copy
* `settings` for colors, visible sections and the terminal style switch
* the same numbers [in your shell](#command-line), no display needed

`ctrl+1` to `ctrl+9` and `ctrl+0` jump between the ten pages. everything else about the window is in the [gui wiki page](docs/wiki/GUI.md).

the command line, the connections page and the newer task manager stuff are on `main` (and so in the one liner and `archvital-git`), not in the tagged release yet.

## command line

```bash
archvital overview            # the whole machine on one screen
archvital ps -s mem -n 10     # ten biggest memory users
archvital process 1234        # details, plus an identity like PID:STARTTICKS
archvital kill 1234:5678      # only hits that exact process, not a reused pid
archvital connections -l      # what's listening
archvital top                 # live view, q quits
archvital diagnostics --json  # for scripts
```

`archvital` on its own (or `archvital gui`) still opens the window. every command, flag and exit code is in the [cli wiki page](docs/wiki/CLI.md).

## terminal style

flip `settings -> appearance -> terminal style` and the whole app turns into something that fits next to dwm: monospace, square corners, segmented bars. it applies instantly, and both looks keep their own colors. more in the [terminal style wiki page](docs/wiki/Terminal-Style.md).

it's on `main` and in `archvital-git`. the tagged release doesn't have it yet.

### boot screen
<img src="docs/screenshots/boot.png" alt="boot screen with a segmented loading bar" width="700">

shown on startup in terminal style. any key or click skips it.

### overview
<img src="docs/screenshots/overview.png" alt="overview page in terminal style" width="700">

cpu, memory, gpu, disk, network, uptime and load on one screen, with host and kernel on top.

### cpu
<img src="docs/screenshots/cpu.png" alt="cpu page with per core bars" width="700">

total load, package temperature and history, then usage, clock and temperature per core.

### memory
<img src="docs/screenshots/memory.png" alt="memory page with top consumers" width="700">

ram and swap with history, and the processes eating most of it.

### settings
<img src="docs/screenshots/settings.png" alt="settings page with the terminal style switch" width="700">

the style switch, plus accent and surface colors.

## classic style

the default. rounded cards and a cyan accent.

<img src="docs/screenshots/classic.png" alt="classic style overview" width="700">

## docs

the longer version of everything lives in the [wiki](docs/wiki/Home.md):

* [installation](docs/wiki/Installation.md)
* [gui](docs/wiki/GUI.md)
* [cli](docs/wiki/CLI.md)
* [terminal style](docs/wiki/Terminal-Style.md)
* [building](docs/wiki/Building.md)
* [troubleshooting](docs/wiki/Troubleshooting.md)

## tech stack

* `c++20` for the actual work
* `qt6` for the ui and the worker thread that polls everything
* plain `/proc`, `/sys`, and a couple of optional helper binaries (`nvidia-smi`, `nethogs`) instead of some heavy monitoring framework
* `cmake` to build it

## how to run it

the fastest way, if you just want to see it running:

```bash
cmake -B build
cmake --build build
./build/archvital
```

if you already have a `build/` folder, this is usually enough:

```bash
cmake --build build
./build/archvital
```

### actually installing it

one liner, downloads the latest build of `main` (x86_64), installs the binary, registers the desktop entry and icon. it asks for `sudo`:

```bash
curl -fsSL https://raw.githubusercontent.com/T9Tuco/archvital/main/install.sh | bash
```

the same command works for updates. if a newer version is out, the app shows `↑` next to the version number in the bottom left of the sidebar, click it and the command is right there.

on arch, there's aur packages instead:

```bash
yay -S archvital      # stable release
yay -S archvital-git  # latest commit
```

both install the binary, desktop entry, and icon. stable tracks tagged releases, git builds whatever is currently on `main`.

or build and install it yourself:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
sudo cmake --install build
```

### uninstalling

if you went the one liner route:

```bash
sudo rm /usr/local/bin/archvital
sudo rm /usr/share/applications/archvital.desktop
sudo rm /usr/share/pixmaps/archvital.svg
```

if you ran `cmake --install` yourself with the `/usr` prefix from above, the binary is `/usr/bin/archvital` instead.

if you went through aur:

```bash
yay -R archvital
# or
yay -R archvital-git
```

## requirements

you'll mainly need:

* linux
* `qt6`
* `cmake`
* a c++ compiler with `c++20` support

on arch that's roughly:

* `qt6-base`
* `cmake`
* `gcc` or `clang`

optional:

* `nethogs`, for the per process network column in the window (needs packet capture rights, usually fine without root since the arch package sets the capabilities)
* `nvidia-smi`, for nvidia gpus
* `ttf-jetbrains-mono-nerd`, the font for terminal style

per process gpu usage works on amdgpu and i915. on nvidia there's no percentage per process.

## what's in here

* [`src/core`](./src/core) handles system data collection and the shared data structs
* [`src/cli`](./src/cli) is the command line side
* [`src/sections`](./src/sections) has the actual app pages
* [`src/ui`](./src/ui) has reusable bits like the sidebar, cards, sparklines, and bars
* [`src/mainwindow.cpp`](./src/mainwindow.cpp) wires it all together

## settings and persistence

archvital remembers a few things so it feels like a normal desktop app instead of a goldfish:

* window geometry
* collapsed sidebar state
* last opened section
* selected theme colors, per style
* whether terminal style is on
* which sections are shown or hidden

all through `qsettings`.

## current status

it's usable and feels pretty solid day to day, but still actively evolving. if you spot rough edges, weird readings, or ui stuff that feels off, that's useful feedback, not nitpicking.

## contributing

sure, if something's broken or missing:

1. clone the repo
2. make a branch
3. build it, test your change
4. open a pull request

small, focused changes are the easiest to review and the easiest to merge.

## license

mit. do what you want.
