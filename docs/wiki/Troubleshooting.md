# troubleshooting

## `archvital cpu` opens the window instead of printing

your version is older than the cli. the 1.4.1 release doesn't have it. check `archvital --version` and `which -a archvital` (an old copy in `/usr/local/bin` can shadow a newer one), then use the one liner or `archvital-git`.

## the window doesn't open over ssh

it needs a display. the [commands](CLI.md) don't.

## it won't start after the one liner

the binary is built on current arch. check what's missing:

```bash
ldd "$(command -v archvital)" | grep "not found"
```

on arch, do a full system update and make sure `qt6-base` is installed. on other distros, [build it yourself](Building.md).

## network column in tasks shows `—`

that needs `nethogs` with packet capture rights.

```bash
sudo pacman -S nethogs
getcap "$(command -v nethogs)"
```

if `getcap` prints nothing:

```bash
sudo setcap cap_net_admin,cap_net_raw,cap_dac_read_search,cap_sys_ptrace+ep "$(command -v nethogs)"
```

that lets any local user run `nethogs` with those rights, so decide if you want that. restart archvital afterwards.

## gpu shows nothing

supported: amdgpu and i915 through hwmon, nvidia through `nvidia-smi`. make sure `nvidia-smi` runs on its own. which values show up depends on the driver.

## gpu % per process shows `—`

only amdgpu and i915 expose that. processes you can't inspect stay empty.

## connections or process details say `-` or `no access`

they belong to another user. run as root if you really need them.

## can't kill or renice

exit status 4 or a "not permitted" toast means it isn't your process. lowering nice also needs root.

## terminal style uses the wrong font

install `ttf-jetbrains-mono-nerd`, then restart.

## reset settings

```bash
rm -r ~/.config/archvital
```

## something else

open an issue with your version (`archvital --version`), distro, gpu driver and what you saw. skim anything you paste for hostnames and addresses first.
