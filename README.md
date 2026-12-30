# MeeGo rootfs builder

Builds root filesystems with MeeGo 1.2 Harmattan (the Nokia N9 system, PR1.3)
on a Debian base. They run in QEMU, or on newer phones next to Ubuntu Touch or
Droidian. There MeeGo runs in a container with its own X server and nothing is
flashed. The exception is the `titan-native` work, which boots from slot b.

This is a work in progress for a few specific phones, not a finished product.

## Building the armhf rootfs

You need [debos](https://github.com/go-debos/debos) and Nokia's PR1.3 packages.
The packages are not in this repo. `build.sh` expects them next to it, in
`../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs`.

    ./build.sh                    # image that boots in QEMU
    ./build.sh --flavor device    # for a phone, without a kernel
    ./run-qemu.sh                 # boot output/debian-meego-bookworm-armhf.tar.gz

`./build.sh --help` lists the other options. The images have test logins with
known passwords (`root:root`, `user:user`), so do not expose them to a network.

## What is where

| Path | What |
|---|---|
| `meego-rebuild.yaml` | the debos recipe |
| `scripts/` | setup steps of the image, session scripts |
| `src/` | our shims between MeeGo and a modern system (audio, battery, input, graphics) |
| `ut-overlay/`, `ut-host/` | built shims for the container and for the Ubuntu Touch side |
| `device-overlay/` | files for one phone model |
| `packages-*/` | prebuilt packages the recipe adds |
| `notes/` | how it runs on real phones; start with `ut-container.md` |

## Branches

| Branch | What |
|---|---|
| `main` | armhf rootfs on Debian bookworm |
| `multilib-forky` | arm64 Debian forky base, armhf only for MeeGo's prebuilt programs |
| `titan-native` | MeeGo booted directly on the Titan 2 Elite from slot b |
| `g81` | G81 "18 Pro Max" (MT6580): session, device files; see `notes/g81.md` |
| `droidmedia-remote` | camera through the phone's Android media service |
| `qt4-arm64` | Qt 4.8.7 for arm64 |
| `meego-arm64` | MeeGo Touch libraries and open home screen for arm64 |
| `meego-arm64-home` | Nokia's home app for arm64 |
| `meego-arm64-rootfs` | rootfs with the arm64 home app for Ubuntu Touch |
| `meego-arm64-settings` | all of the arm64 work above, plus the Settings app |

For the arm64 packages see `src/native/README.md` on
[`meego-arm64-settings`](https://github.com/ReN9-MeeGo/meego-rootfs-builder/blob/meego-arm64-settings/src/native/README.md).

## Related repos

- [settings-applets](https://github.com/ReN9-MeeGo/settings-applets),
  [meegotouch-controlpanelapplets](https://github.com/ReN9-MeeGo/meegotouch-controlpanelapplets),
  [duicontrolpanel](https://github.com/ReN9-MeeGo/duicontrolpanel): the Settings app and its pages
- [meegotouchhome-nokia](https://github.com/ReN9-MeeGo/meegotouchhome-nokia),
  [meegotouchhome](https://github.com/ReN9-MeeGo/meegotouchhome): the home screen
- [mcompositor-swipe](https://github.com/ReN9-MeeGo/mcompositor-swipe): the swipe gestures

## License

Our scripts and sources are under the BSD 3-Clause license. See `LICENSE.BSD`.
Files with their own license notice keep it, and patches follow the license of
the project they change. The prebuilt packages in `packages-*/` and imported
sources stay under their own licenses.
