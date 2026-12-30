# installation

x86_64 linux. arch is what it's built for and tested on.

## one liner

```bash
curl -fsSL https://raw.githubusercontent.com/T9Tuco/archvital/main/install.sh | bash
```

it downloads the `latest` prerelease (rebuilt on every push to `main`) and uses `sudo` to install:

* `/usr/local/bin/archvital`
* `/usr/share/applications/archvital.desktop`
* `/usr/share/pixmaps/archvital.svg`

it does not install dependencies. you need `qt6-base` already. want to read it first? it's [`install.sh`](../../install.sh), about twenty lines.

## aur

```bash
yay -S archvital      # newest tagged release
yay -S archvital-git  # latest commit on main
```

they conflict with each other, so pick one. both put the binary in `/usr/bin`.

## from source

see [building](Building.md).

## updating

* one liner: run it again
* aur: update with your aur helper. for `-git`, `yay -S archvital-git` rebuilds from the current `main`

the window checks github for a newer tagged release on startup. if there is one, `↑` shows up next to the version at the bottom of the sidebar. it suggests the one liner, so if you installed from aur, update through aur instead.

## uninstalling

```bash
# one liner
sudo rm /usr/local/bin/archvital /usr/share/applications/archvital.desktop /usr/share/pixmaps/archvital.svg

# your own cmake --install with the /usr prefix
sudo rm /usr/bin/archvital /usr/share/applications/archvital.desktop /usr/share/pixmaps/archvital.svg

# aur
yay -R archvital       # or archvital-git
```

settings stay in `~/.config/archvital/`. delete that folder if you want them gone too.

don't mix the one liner and aur: `/usr/local/bin` usually comes first in `PATH` and hides the packaged one.
