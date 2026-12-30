# building

## what you need

* `qt6-base` (widgets, core, network)
* `cmake` 3.20 or newer
* `gcc` or `clang` with `c++20`

```bash
sudo pacman -S --needed qt6-base cmake gcc make
```

## build and run

```bash
git clone https://github.com/T9Tuco/archvital.git
cd archvital
cmake -B build
cmake --build build --parallel
./build/archvital
```

## test

```bash
ctest --test-dir build --output-on-failure
```

that runs the cli smoke test in `tests/cli_smoke.sh`.

## install

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
sudo cmake --install build
```

## layout

* `src/core`: data collection and shared structs, used by window and cli
* `src/cli`: commands, output, `top`
* `src/sections`: the pages
* `src/ui`: reusable widgets
* `src/mainwindow.cpp`: wires the window together

## how releases happen

* every push to `main` builds, tests and replaces the `latest` prerelease. `install.sh` downloads that one
* a `v*.*.*` tag creates a versioned release and updates the aur packages. `archvital` (aur) builds from that tag

`scripts/bump-version.sh 1.2.3` sets the version, commits, tags and pushes. it's for the maintainer.
