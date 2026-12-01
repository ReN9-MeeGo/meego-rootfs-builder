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

The CSF Mesa (`-Dgbm=enabled -Dopengl=false -Dgles1=enabled -Dshader-cache=disabled`, see
GPU below) is built on buildvm for both arches: armhf (`build-armhf`, MeeGo clients) goes in
`input/titan2-elite/mesa-kbase-csf/lib`, arm64 (`build-arm64-native`, Xorg glamor, configured
with `--libdir=lib/aarch64-linux-gnu -Dplatforms=`) in its `aarch64-linux-gnu` subdir. Both
stripped:

    rsync -a ~/UT/mesa/deploy-csf-armhf.gbm/opt/mesa-kbase-csf/lib/ --exclude pkgconfig stage/lib/
    rsync -a ~/UT/mesa/deploy-csf-arm64-native/opt/mesa-kbase-csf/lib/ --exclude pkgconfig stage/lib/
    find stage -name '*.so*' -type f -exec llvm-strip-21 --strip-unneeded {} +
    rsync -a --delete stage/ build-pc:MeeGo/rootfs-builder-multilib/input/titan2-elite/mesa-kbase-csf/

On build-pc (`BUILD_HOST_NET=1` because root podman cannot create its bridge there):

    sudo BUILD_HOST_NET=1 ./build.sh --flavor device --device titan2-elite
    scripts/titan2-elite/make-init-boot-b.sh init_boot_a.img init_boot_b.img

On the phone, from UT on slot a, with the tarball, `init_boot_b.img`, `install-slotb.sh` and
`meego-bootctl` in one directory:

    ./install-slotb.sh rootfs debian-meego-forky-arm64-titan2-elite.tar.gz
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

The display needs these, in `meego-session-device` and the Titan defaults:

- hwcomposer cannot initialise natively (`hwc_adapter ... error: -38`) and init restarts it
  every ~5 s; each new instance takes DRM master, so `ctl.stop` alone loses the race with Xorg
  (`drmSetMaster failed: Device or resource busy`). `MEEGO_HWC_STUB` bind-mounts a sleeping
  stub over its binary inside the container.
- `DRM_HOOK_BLOCK_SETPROP=0`: the Q25 hook blocks connector property sets; 6.18 takes them.
- A modeset to the mode already set is a no-op, so the panel is never prepared. Stepping the
  refresh rate (`MEEGO_XRANDR_RATES="90 60"`) forces prepare/enable in one commit.
  Never `xrandr --off`: `mtk_drm_crtc_mode_check` copies a nameless mode into the off state,
  and every later SETCRTC fails with "active without enabled" until reboot.
- The panel's brightness register is 0 after every enable. `MEEGO_BACKLIGHT` writes it via
  `/proc/mtkfb`; the LED sysfs path can drop the write (AAL, cached value).
- The DSI panel runs in command mode and only shows a frame when one is committed.
  mediatek_drm has no DIRTYFB; `DRM_HOOK_DIRTY_FLIP=1` turns it into a same-fb page flip.
- X's DPMS blanking is switched off; nothing would wake the panel again.

`scripts/titan2-elite/xorg-on-ut.sh` runs the same Xorg on card0 under UT (hwcomposer and
lightdm stopped) to test the display without booting slot b. Lomiri needs a reboot after it.

GPU: `/opt/mesa-kbase-csf/lib` is the CSF Mesa built with `-Dgbm=enabled -Dopengl=false
-Dgles1=enabled` (from `input/`, see above). Xorg glamor runs on it, and so do mcompositor and the
home screen. Mesa logs EGL errors only with both `EGL_LOG_LEVEL=debug` and
`MESA_LOG_LEVEL=debug`. `MEEGO_SOFTWARE=1` gives the llvmpipe session.

- Without `-Dgles1=enabled`, the GBM display inside Xorg offers no configs ("No DRI
  config supports native format", EGL_BAD_CONFIG), while a standalone GBM+EGL test works.
- Debian's glamor 21.1.7 backs GLES pixmaps with GL_RGBA textures that hold X's BGRA
  bytes. Exporting one (DRI3, compositing) copies it into a real ARGB8888 GBM buffer, which
  swaps red and blue: apps show blue where they should be yellow. `src/glamor-gles`
  builds the module into `device-overlay/titan2-elite/usr/lib/xorg/modules`:
  - glamor-gles-bgra.patch is the upstream 21.1.x change to GL_BGRA textures.
  - glamor checks `glGetError()` after allocating a texture, and a failed readback or
    upload (below) leaves GL_OUT_OF_MEMORY pending. The allocation then "failed", the
    pixmap stayed in memory and could not be exported: black windows in mcompositor.
    The patch drains old errors first.
- Under r44, a 32-bit process cannot CPU-map an imported dma-buf ("kbase: no CPU mapping
  for imported dma-buf"): the context has a SAME_VA zone, so the 32-bit `mmap_import`
  path is skipped. glamor reports it as GL_OUT_OF_MEMORY on a software fallback.
  This is why sysuid's status bar stays empty: its shared pixmap is exported to the
  compositor, so it lives in a dumb buffer, and every lock (XGetImage) and unlock
  (XPutImage) from libegllocksurface fails. Mapping imports as dumb buffers through
  card0 (PRIME + MAP_DUMB) in Mesa did not fix it and broke compositing, so it was
  dropped.

## Audio

The vendor partition has only 64-bit audio HALs (`/vendor/lib64/hw`), so an armhf
PulseAudio cannot load them. `meego-pa-droid` runs UT's aarch64 PulseAudio 17 with
module-droid instead, from slot a's rootfs (`system_a`, mounted read-only at
`/run/meego-ut`), chrooted in a private mount namespace. MeeGo apps are its clients.

What the chroot needs, each found the hard way:
- `GLIBC_TUNABLES=glibc.rtld.optional_static_tls=4096` and the `libtls-padding.so`
  preload. UT sets both for every session process. Without them the hybris linker
  fails with "cannot allocate memory in static TLS block".
- `/android/linkerconfig`. UT's `lxc-android-ready` fills it; natively nothing does,
  so the script copies the container's `/linkerconfig` and adds the
  `/android`-prefixed path variants the same way.
- The APEXes. apexd mounts them only in the container's mount namespace, and a bind
  from there drops the submounts. The script mounts each apex loop device again
  (read-only) at the same path. Without this, bionic's `libc.so` is not found.

Sockets: PA in `/run/pulse-droid` (`native`, plus `dbus-socket` for ngfd's
stream-restore). `/run/pulse/dbus-socket` belongs to audio-shim (MainVolume1). Without
it, sysuid's volume extension aborts on a NULL D-Bus connection.
`meego-session-device` starts PA, audio-shim, bme-shim and ngfd, and exports
`PULSE_SERVER`. sysuid also needs `libegllocksurface.so` preloaded on the GL path
(EGL_KHR_lock_surface2, src/egl-locksurface), or it aborts after start-up.

## Display power (mce)

Sailfish mce and dsme run natively, arm64, in place of Harmattan's armhf ones.
`src/sailfish-system/build-forky.sh` builds them in forky containers into
`packages-sailfish/`; libiphb0 is built for armhf too, as the M-A:same library must
match on both arches. The daemons are `Multi-Arch: foreign`, so armhf packages that
depend on mce or dsme take them. mce dims after 30 s and blanks 3 s later; the power
key toggles the display.
- mce switches the panel through the compositor, `org.nemomobile.compositor`
  `setUpdatesEnabled(b)`, which lipstick implements on Sailfish. Without it mce goes to
  "logical off" at once. `compositor-shim` (src/compositor-shim) owns the name and runs
  `/usr/libexec/meego-display-power on|off`.
- lcd-backlight 0 only dims this AMOLED; `backlight:0` through /proc/mtkfb turns the
  pixels off. "on" sets `MEEGO_BACKLIGHT` again, and mce's own lcd-backlight writes then
  take over the level.
- logind powered the phone off on a short power key press alongside mce, hence
  `logind.conf.d/50-mce-powerkey.conf`.
- compositor-shim.service must not be `Before=mce.service`. mce is
  `DefaultDependencies=no` and `Before=basic.target`, so that makes an ordering cycle
  and systemd silently drops mce.
- dsme needs `--exec-prefix=/usr` at configure time. Without it, it tries to run
  `NONE/sbin/dsme-server`. An upgraded `/etc/dbus-1/system.d/dsme.conf` came out 0600,
  so the bus ignored it.

## Open

- GPU: apps still draw through X11 raster, not GLES.
- No status bar (see the kbase dma-buf note under Session).
- TitanKey keyboard: UT remaps it with keyd; MeeGo gets the raw keys.
- Modem/telephony shims are the container's (ut-overlay) and are not started natively.
- Audio borrows UT's PulseAudio from `system_a`, so a UT update can change it under us.
  An aarch64 PA + module-droid of our own would remove that dependency.
