# archvital

[![GitHub Release](https://img.shields.io/github/v/release/T9Tuco/archvital?label=latest%20release&color=4f8ef7)](https://github.com/T9Tuco/archvital/releases/latest)
[![AUR Version](https://img.shields.io/aur/version/archvital?label=AUR%20stable&color=4f8ef7)](https://aur.archlinux.org/packages/archvital)
[![AUR Version](https://img.shields.io/aur/version/archvital-git?label=AUR%20git&color=6ea8fe)](https://aur.archlinux.org/packages/archvital-git)

hi, i'm tuco. this is archvital, a desktop system monitor for linux that i built because i wanted something between "ancient terminal table" and "visual cockpit with forty gauges".

if you're here, you're probably one of these:

* an arch user deciding if this replaces btop/htop or just sits next to them
* someone who found it on aur and wants to see the source before installing
* a recruiter trying to figure out if i'm serious (im not)
* me, checking if the latest release actually builds

## what is this place?

it's a qt6/c++20 app that watches your machine and tries to stay calm about it. just the numbers you actually look at:

* `overview` for the important stuff at a glance
* dedicated pages for `cpu`, `memory`, `gpu`, `disks`, `network` and `tasks`
* per process network and gpu usage in the task manager (network needs `nethogs`, gpu needs an amdgpu/i915/nvidia driver)
* `diagnostics` runs a few health checks (failed systemd units, journal errors, temps, swap, zombies) and gives you a report to copy
* `settings` for colors, visible sections and the terminal style switch

## terminal style

flip `settings -> appearance -> terminal style` and the whole app turns into something that fits next to dwm: monospace, square corners, segmented bars. it applies instantly, and both looks keep their own colors.

it's on `main` and in `archvital-git`. the tagged release doesn't have it yet.

### boot screen
<img src="how it looks/terminal/boot.png" alt="boot screen with a segmented loading bar" width="700">

shown on startup in terminal style. any key or click skips it.

### overview
<img src="how it looks/terminal/overview.png" alt="overview page in terminal style" width="700">

cpu, memory, gpu, disk, network, uptime and load on one screen, with host and kernel on top.

### cpu
<img src="how it looks/terminal/cpu.png" alt="cpu page with per core bars" width="700">

total load, package temperature and history, then usage, clock and temperature per core.

### memory
<img src="how it looks/terminal/memory.png" alt="memory page with top consumers" width="700">

ram and swap with history, and the processes eating most of it.

### settings
<img src="how it looks/terminal/settings.png" alt="settings page with the terminal style switch" width="700">

the style switch, plus accent and surface colors.

## classic style

the default. rounded cards and a cyan accent.

<img src="how it looks/2026-04-19-224810_1914x1068_scrot.png" alt="classic style overview" width="700">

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

one liner, downloads the latest build, installs the binary, registers the desktop entry and icon:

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

if you went the one liner or manual route:

```bash
sudo rm /usr/local/bin/archvital
sudo rm /usr/share/applications/archvital.desktop
sudo rm /usr/share/pixmaps/archvital.svg
```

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
* `ttf-jetbrains-mono-nerd` (optional, the font for terminal style)
* `cmake`
* `gcc` or `clang`

optional, for extra task manager columns:

* `nethogs`, for per process network usage (needs packet capture rights, usually fine without root since the package ships the right capabilities)

## what's in here

* [`src/core`](./src/core) handles system data collection and the shared data structs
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
