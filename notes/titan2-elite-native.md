# MeeGo natively on the Titan 2 Elite, from slot b

MeeGo boots as PID 1 from slot b, while Ubuntu Touch keeps slot a. Nothing on slot a
changes. Slot b boots once per `activate`; every slot-b boot switches slot a back on early.

## How it boots

| slot b partition | content |
|---|---|
| `boot_b` | copy of `boot_a` (UT's 6.18.33-4k kernel) |
| `vendor_boot_b` | copy of `vendor_boot_a` (vendor modules, dtb, `systempart=` cmdline) |
| `tee_b` | copy of `tee_a` (slot b had an older stock TEE; all other firmware already matched) |
| `init_boot_b` | UT's `init_boot_a` + `scripts/titan2-elite/halium-meego-slotb.patch` |

The rootfs is an ext4 image on userdata, `/userdata/meego/rootfs.img`. `system_b` in `super`
is only 330 MB (stock Android erofs), so it cannot hold MeeGo without repartitioning `super`.

UT's `init_boot` ramdisk is **two concatenated cpio archives**: the generic Halium ramdisk and
the device overlay (`/init`, `kmod`, `scripts/halium`, telnet panic). The overlay's
`scripts/halium` is the one that runs. It reads the slot only from `/proc/cmdline`, and this
bootloader passes `androidboot.slot_suffix` in bootconfig only, so the script always falls back
to `_a`. The patch reads the slot from `/proc/bootconfig`: on slot b, with
`/userdata/meego/rootfs.img` present, the image becomes the root (loop-mounted rw because of
`/.writable_image`). Without the image, slot b boots UT's `system_a` as before.

`scripts/titan2-elite/cpio-replace.py` swaps that one file in place, so every other entry keeps
its ownership and mode; `make-init-boot-b.sh` rebuilds the image (lz4 legacy, header v4, unsigned
AVB hash footer like UT's).

The 6.18 kernel's modules live in UT's rootfs, not on vendor. `install-slotb.sh rootfs` copies
them into the image together with UT's modprobe setup (`titan2elite-test-gki.conf`,
`dlkm-insmod`, `zz-titan2elite-618.conf`) and `android-rootfs.img` for the Android container,
then runs the image's own `depmod` (armhf runs natively on the phone). UT's main module
list is `/usr/lib/modules-load.d/titan2elite.conf`: without it the modem boots before
`ccci_dpmaif`/`ccci_ccif` are loaded, trips a DEVAPC violation and the kernel BUG()s.
Droidian's `mount-android.sh` falls back from the empty `vendor_b` to `vendor_a` by itself.

## Build and install

On build-pc (`BUILD_HOST_NET=1` because root podman cannot create its bridge there):

    sudo BUILD_HOST_NET=1 ./build.sh --flavor device --device titan2-elite
    scripts/titan2-elite/make-init-boot-b.sh init_boot_a.img init_boot_b.img

On the phone, from UT on slot a, with the tarball, `init_boot_b.img`, `install-slotb.sh` and
`meego-bootctl` in one directory:

    ./install-slotb.sh rootfs debian-meego-bookworm-armhf-titan2-elite.tar.gz
    ./install-slotb.sh boot init_boot_b.img     # saves the old _b to /userdata/meego/backup-b
    ./install-slotb.sh activate 3               # slot b next, 3 tries
    sudo reboot

`./install-slotb.sh restore` puts the saved `_b` partitions back and makes slot a active.

## Getting back to UT

Slot b is one-shot. Something during boot (likely the Android container's boot
control) marks slot b successful, so the bootloader's tries counter never falls back
by itself. `meego-boot-watchdog` therefore makes slot a active again early in every
slot-b boot, then reboots after 10 minutes; any crash before that also lands in UT.

- `touch /run/meego-keep-boot` skips the reboot for this boot.
- `touch /etc/meego-keep-slot-b` keeps booting slot b.
- `./install-slotb.sh activate` boots slot b once more.
- `fastboot set_active a` from the bootloader.

## Debugging a failed boot

From UT: `meego-bootcap` writes `/userdata/meego/cap/<date>/` (pstore of the previous crash,
live dmesg, journal and state at 20/45/90/180 s, Xorg and session logs). The image itself has a
persistent journal: `sudo mount -o loop /userdata/meego/rootfs.img /mnt` and
`journalctl -D /mnt/var/log/journal`. `touch /mnt/etc/meego-no-autostart` keeps the session from
starting on the next boot.

Over USB: NCM gadget, the phone is `10.15.19.82` and serves DHCP; `ssh root@10.15.19.82`
(`root`/`root`).

## Session

`meego-session.service` starts `meego-session-device` 15 s after the Android container and USB
networking. Device settings are in `/etc/default/meego-device`. Touch is `fts_ts` through
`mtev`; it already reports screen coordinates.

The display took four fixes, found on the first boots:

- hwcomposer cannot initialise natively (`hwc_adapter ... error: -38`) and init restarts it
  every ~5 s; each new instance takes DRM master, so `ctl.stop` alone loses the race with Xorg
  (`drmSetMaster failed: Device or resource busy`). `MEEGO_HWC_STUB` bind-mounts a sleeping
  stub over its binary inside the container.
- The panel is a VTDR6130A AMOLED; it only powers up through DPMS-on, which the Q25 hook
  blocks. `DRM_HOOK_BLOCK_SETPROP=0` lets it through (no panic on 6.18).
- Xorg's first modeset fails with EINVAL and leaves the panel unprepared; a second one
  (`MEEGO_XRANDR_OUTPUT=DSI-1`, after Xorg is up, with `-noreset`) prepares and enables it.
  X's DPMS blanking is then switched off.
- The DSI panel runs in command mode and only shows a frame when one is committed.
  mediatek_drm has no DIRTYFB, so Xorg stops sending updates and the panel keeps the frame of
  the last modeset. `DRM_HOOK_DIRTY_FLIP=1` turns DIRTYFB into a same-fb page flip. Untested:
  set it in `/etc/default/meego-device` when trying it.

## Open

- First boot is untested: the Xorg DRM hook was written for the Q25's mediatek-drm on 5.10.
- GPU: `/opt/mesa-kbase-csf` is not in the image yet, and Xorg glamor on card0 runs into the
  dumb-buffer mmap gap noted in the container work.
- TitanKey keyboard: UT remaps it with keyd; MeeGo gets the raw keys.
- Audio, modem, battery shims are the container's (ut-overlay) and are not started natively.
