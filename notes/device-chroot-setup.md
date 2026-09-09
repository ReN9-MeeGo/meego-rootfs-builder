# Running MeeGo on a real device without flashing — current setup on `halium-usb`

Inspected 2026-07-27. This documents the mechanism already working on the phone, so we can
repeat it with the `rootfs-builder-debos` output instead of the Scratchbox chroot.

## The device

| | |
|---|---|
| Host alias | `droidian@halium-usb` (10.15.19.82), sudo password `1234` |
| Hostname | `ZinwaQ25` — Zinwa Q25, MediaTek MT6789 |
| OS | Droidian (Halium), kernel 5.10.247, **aarch64** |
| Display | **720x720** square, `/dev/dri/card0` = mediatek DRM |
| Touchscreen | `s2716b_ts`, `/dev/input/event3`, reports 0..2492 on both axes |
| Free space | 22 GB on `/` |

## What the setup actually is

Nothing is flashed and nothing replaces Droidian. Droidian keeps running; its graphical stack is
just stopped, an Xorg server is started on the bare DRM device, and the MeeGo userland runs as an
unprivileged **bubblewrap container** that talks to that X server. Everything is driven by hand
from a shell — there is no unit, no launcher script, no automation.

### Step 1 — free the display (as root on the Droidian side)

```sh
systemctl stop phosh
systemctl stop android-service@hwcomposer
systemctl stop kmsconvt@tty1
systemctl mask kmsconvt@tty1          # stays masked
```

### Step 2 — start Xorg on the host, not in the chroot

As **root**, from `~droidian` (the hook path is taken from `$(pwd)`):

```sh
export LD_PRELOAD=$(pwd)/libdrm_cursor_hook.so     # REQUIRED — Xorg crashes without it
Xorg -novtswitch -sharevts vt0 :0
```

Runs the `modesetting` driver straight on the mediatek DRM node.

**Both cursor workarounds are needed together**, and the `LD_PRELOAD` one is not optional. The
mediatek DRM driver takes a NULL deref in `mtk_atomic_complete()` and panics the kernel when X
disables the hardware cursor (`DRM_IOCTL_MODE_CURSOR` with `handle=0`). `~/libdrm_cursor_hook.so`
(source `~/drm_cursor_hook.c`, built with `~/build.sh`, documented in `~/README.md`) intercepts
`ioctl()` on `/dev/dri/card*` and swallows those cursor-disable calls before they reach the kernel.
Verified in the live session: the library is mapped into the running Xorg process.

Note that `~/README.md` claims `LD_PRELOAD` cannot work with Xorg because Xorg is setuid. **That
caveat does not apply here** — it is generic upstream advice. On this Droidian image
`/usr/lib/xorg/Xorg` is plain `-rwxr-xr-x` with no `Xorg.wrap` and no file capabilities, and it is
launched directly from a root shell, so the preload is honored normally.

The X config is the second half of the workaround,
`/etc/X11/xorg.conf.d/10-modesetting.conf`:

```
Section "Device"
  Identifier "card0"
  Driver "modesetting"
  Option "HWCursor" "off"
  Option "SWCursor" "true"
EndSection
```

`/etc/X11/xorg.conf.d/20-mtev.conf` — touchscreen, see below.

There is **no X authority in play**: Xorg is started without `-auth`, so any local client can
connect. Nothing sets up xauth for the container.

### Step 3 — enter the MeeGo container

```sh
cd ~
bwrap --unshare-user --bind arm-qemu-rm680-chroot / --tmpfs /tmp --dev /dev \
      --proc /proc --ro-bind /sys /sys --uid 29999 --gid 29999 -- /bin/sh -l
```

bubblewrap 0.11.0 from Droidian's own packages. uid/gid 29999 is `user` in the chroot's
`/etc/passwd` — the normal Harmattan user.

### Step 4 — start the session inside the container

```sh
export DISPLAY=:0
export TOUCHSCREEN_DEVICE_NAME=s2716b_ts
meego-sb-session start          # add "landscape" for the landscape target
```

`meego-sb-session` runs the symlinks in `/etc/meego-sb-session/session.enabled` in order:
`000 env → 00dbus-system → 01dbus-session → 05gconfd → 08timed → 09messageserver →
14themedaemon → 15compositor → 19sysuid → 20input-method → 30qttas → 35applauncherd →
40tracker → 59home`.

Confirmed running right now: `Xorg`, `bwrap`, `mthemedaemon`, `meego-im-uiserver`,
`meegotouchhome -software -o`, plus the weather event extension.

## Why it works — the three non-obvious bits

**1. No emulation.** The chroot binaries are 32-bit ARM EABI5 (`/lib/ld-linux.so.3`, i.e. armel).
They run *natively* on the aarch64 kernel via aarch32 compat mode. There is no qemu binary and no
`qemu-arm` binfmt registration on the device — the only binfmt entry is `python3.13`. The "qemu"
in the directory name is only the Scratchbox target's name.

**2. X reaches the container through the abstract socket.** `--tmpfs /tmp` hides
`/tmp/.X11-unix/X0` from the container, but bwrap is *not* given `--unshare-net`, so the container
stays in the host network namespace and can reach Xorg's abstract socket `@/tmp/.X11-unix/X0`.
Both listeners exist; the abstract one is what the MeeGo clients use. Do not add `--unshare-net`.

**3. The touchscreen needed two separate hacks.**

*X side:* Nokia's `mtev` driver, built from `github.com/meefik/xorg-input-mtev` in
`~/xorg-input-mtev` and copied to `/usr/lib/xorg/modules/input/mtev_drv.so`. It carries **an
uncommitted local patch** adding `DisplayWidth`/`DisplayHeight` options that rescale raw touch
coordinates (0..2492) onto display pixels, because MeeGo assumes touch coordinates are already in
screen space. Config:

```
Section "InputClass"
        Identifier              "internal-touchscreen"
        MatchIsTouchScreen      "on"
        Driver                  "mtev"
        Option                  "Ignore" "off"
        Option                  "DisplayWidth" "720"
        Option                  "DisplayHeight" "720"
EndSection
```

That patch only exists as a working-tree diff on the phone — back it up before touching that repo.

*MeeGo side:* `libstrncmphook.so`, `LD_PRELOAD`ed inside the container. MeeGo's swipe/gesture code
hardcodes a `strncmp` against the Nokia touchscreen name; the hook forces that comparison to match
whatever `$TOUCHSCREEN_DEVICE_NAME` says. Source is on the workstation at
`~/MeeGo/swipehook/strncmp_hook.c` (30 lines, plain Makefile) — **must be rebuilt for the target
ABI**, the copy in the chroot is armel. It is wired in by two session scripts that were edited
in place, `15compositor` and `59home`:

```sh
export LD_PRELOAD=/usr/lib/libstrncmphook.so
export TOUCHSCREEN_DEVICE_NAME="s2716b_ts"
```

## Display geometry

`/usr/share/meegotouch/targets/Default.conf` was edited to match the square panel:

```
[resolution]  X=720  Y=720
[ppi]         X=294  Y=294
[allowedOrientations] keyboardClosed = 0,270
[other]       showStatusBar=true
```

`DefaultPortrait.conf` is `719x720`, ppi 312, orientations `0` only. `05gconfd` selects which of
the two via `/meegotouch/target/name` — `Default` when `meego-sb-session start landscape`,
`DefaultPortrait` otherwise.

## Rendering: software only

No GL acceleration is available on this path. Xorg logs `AIGLX: Screen 0 is not DRI2 capable` and
falls back to `DRISWRAST`. Accordingly the session runs the Scratchbox software profile
throughout: `QT_GRAPHICSSYSTEM=raster`, `mcompositor -software`, `meegotouchhome -software -o`.
This is the opposite of our QEMU setup, where VirGL gives real GL — see the memory note
`meego-session-launch`. **On the device, use the `-software` args, not the device-GL profile.**

Careful with leaked Droidian environment: the container inherits `EGL_PLATFORM=wayland`,
`QT_QPA_PLATFORM=wayland`, `QT_QPA_PLATFORMTHEME=gnome` from the parent shell. They are still set
in the live session, but the in-chroot history shows `unset EGL_PLATFORM` being needed when
mcompositor misbehaved.

## Provenance of the current chroot

`~/arm-qemu-rm680-chroot-prefix-mesa.tar.gz` (815 MB, dated Jan 2026), unpacked into
`~/arm-qemu-rm680-chroot`. It is the Scratchbox rm680 target from the workstation at
`~/MeeGo/arm-qemu-rm680-chroot` (which is itself a git repo). Fixups applied on-device: a manual
`dpkg -i /libxi6_1.3-4-meego400_armel.deb`, and `libstrncmphook.so` dropped into `usr/lib`.

## Running OUR rootfs in the same container — DONE 2026-07-27

Confirmed working on the phone: our Debian-bookworm-armhf + MeeGo rootfs boots in the same
bubblewrap container against the same host Xorg, renders the MeeGo home screen at 720x720, and
**responds to touch** — the user confirmed scrolling between home views on the device.

Deployed as `~/meego-debos-chroot` alongside (not replacing) the Scratchbox chroot:

```sh
# workstation → phone, ~36 MB/s over the usb0 link
cat output/debian-meego-bookworm-armhf.tar.gz | ssh droidian@halium-usb \
    'mkdir -p ~/meego-debos-chroot && tar xzf - -C ~/meego-debos-chroot'
```

Extract as `droidian`, not root: every file then lands as uid 32011, which the unprivileged
user namespace maps to the container uid. The `mknod` failures on `./dev/*` are expected and
harmless — bwrap bind-mounts a real `/dev` over it.

Two helper scripts now live on the phone (copies in `notes/device-scripts/`):
`meego-chroot-user.sh` for running the session, `meego-chroot-root.sh` for package management.

### Confirmed: no emulation needed

`bwrap … /bin/true` succeeds and `meegotouchhome` reports **zero missing libraries**. armhf
hard-float binaries execute natively on the aarch64 kernel exactly as the armel ones do. This was
the main open assumption and it holds.

### Five things that had to be fixed

1. **uid must match the rootfs's own user.** The reference `bwrap` line uses `--uid 29999 --gid
   29999` because that is `user` in the Scratchbox chroot's passwd. Our Debian rootfs has
   `user:x:1000:1000`, and with no passwd entry for 29999 **dbus refuses to start at all**
   ("Could not get password database information for UID of current process"), which takes the
   whole session down. Use `--uid 1000 --gid 1000`.
2. **`XDG_RUNTIME_DIR` and `HOME` leak in from Droidian** pointing at `/run/user/32011` and
   `/home/droidian`, neither of which exists inside. dbus fails on the former. The session script
   sets `HOME=/home/user` and `XDG_RUNTIME_DIR=/tmp/xdg`.
3. **The image shipped no DRI drivers at all.** `libgl1-mesa-dri` is listed in `meego-rebuild.yaml`
   but was absent from the Aug-2025 tarball, so `mcompositor` died with
   `MESA-LOADER: failed to open swrast` → `Cannot initialize EGL display`. Even with `-software`,
   mcompositor initializes EGL and needs a Mesa driver present. Installing `libgl1-mesa-dri`
   (which brings `swrast_dri.so` and `kms_swrast_dri.so`) fixed it. **The 2026-07-10 build already
   contains 42 DRI drivers**, so this is moot on the current image.
4. **dpkg/apt need REAL root, not userns root.** A single-uid user namespace cannot chown to
   arbitrary uid/gid, so packages like `man-db` fail with `error setting ownership … Invalid
   argument` and wedge apt. apt also needs `-o APT::Sandbox::User=root` because it cannot drop
   privileges to `_apt`. Both are solved by installing via `sudo bwrap` **without**
   `--unshare-user` (that is what `meego-chroot-root.sh` does). Note sudo timestamps are
   tty-ticketed and do not survive a non-interactive ssh command, so the password is piped into
   each invocation.
5. **The touch hook must be rebuilt for armhf.** Done on-device: `apt install gcc`, then
   `gcc -Wall -fPIC -g -shared -o /usr/lib/libstrncmphook.so strncmp_hook.c -ldl`. Verified working
   — `MATCH FORCED! Returning 0 instead of actual comparison` appears in `mcompositor.log` and the
   `MSwipeGestureExtension: Couldn't find touchscreen` warning is gone.

Also set `/usr/share/meegotouch/targets/Default.conf` to 720x720 / ppi 294 (the repo default is
N9 480x854 portrait), and launched with the software profile: `QT_GRAPHICSSYSTEM=raster`,
`mcompositor -software`, `meegotouchhome -software -o`, with the Droidian wayland/gnome env
(`EGL_PLATFORM`, `QT_QPA_PLATFORM`, `QT_QPA_PLATFORMTHEME`, `QT_STYLE_OVERRIDE`, `QT_IM_MODULE`)
explicitly unset.

Remaining benign noise, same set as under QEMU: `libEGL warning: DRI2: failed to authenticate`,
missing `com.meego.core.MStatusBar` and `com.nokia.mce` services, `No EGL tfp support`.

### Open issues

- **`meegotouchhome` segfaulted** roughly a minute into the first run. Not yet diagnosed.
- **The status-bar clock does not update** — it showed a stale time across sessions. Independent of
  rendering (the user confirmed touch and scrolling work). Almost certainly the same missing
  `com.nokia.mce` / statusbar service problem noted for sysuid in `meego-session-launch`.
- **Host-side prep is not persistent.** Stopping phosh/hwcomposer/kmsconvt, starting Xorg with the
  cursor-hook preload, and the mtev config must be redone each boot; only the `masked` kmsconvt
  unit survives. All of it is Droidian-side and independent of which rootfs is in the container.

### Current build deployed — full app grid, 2026-07-27

The **2026-07-10 build** (1.09 GB, git head `c776273`) is now deployed on the phone as
`~/meego-v2`, alongside the older `~/meego-debos-chroot`. It renders the **full MeeGo launcher
grid upright at 720x720** with real icons — Gallery, Accounts, Camera, Music, Notes, Clock,
Settings, Documents, Videos, Contacts (screenshot: `notes/device-appgrid-720.png`). The Debian
XTerm/UXTerm entries still show the red placeholder squares, as under QEMU. No rotation problem
on this square panel.

None of the manual fixes from the older image were needed: it already ships 42 DRI drivers, 27
app `.desktop` files, `sysuid`, `applauncherd`/`invoker` and `/usr/bin/meego-session`. Setup was
just: extract, copy the armhf `libstrncmphook.so` across, set `Default.conf` to 720x720, and add
the wrapper.

Launch it with:

```sh
bwrap --unshare-user --bind meego-v2 / --tmpfs /tmp --dev /dev --proc /proc \
      --ro-bind /sys /sys --uid 1000 --gid 1000 -- /bin/sh -lc \
      "/usr/bin/meego-session-device start"
```

`scripts/meego-session-device` (in this repo, installed to `/usr/bin` in the chroot) wraps the
normal `meego-session` with the device-specific environment: software profile
(`MEEGO_SOFTWARE=1`), `ORIENTATION=Default`, the touch hook, a system bus, and the unsetting of
Droidian's leaked variables.

**The leaked variable that actually breaks things is `DBUS_SESSION_BUS_ADDRESS`.** Droidian passes
`unix:path=/run/user/32011/bus` into the container, and `meego-session` only runs `dbus-launch`
when that variable is empty — so it silently skips bus setup and every component dies with
"No DBUS session bus found". `XDG_RUNTIME_DIR` and `HOME` must be redirected for the same reason.

**Tarball/commit skew to watch:** the image was packed at 23:16 on 2026-07-10, but commit
`c776273` ("meego-session: launch sysuid") landed at 03:08 on 07-11 — so the `meego-session`
*inside* the image predates it and never starts sysuid. Copying the repo's current
`scripts/meego-session` into the chroot fixes it. Rebuild the image to make this go away.

### Note on which build to deploy

The image first deployed here was the **Aug-2025** one from the build-pc checkout. The current build
lives on **fujitsu** (`user@build-host:build/MeeGo/rootfs-builder-debos`, Tailscale; also
192.168.1.109): `output/debian-meego-bookworm-armhf.tar.gz`, **1.09 GB, 2026-07-10**, git head
`c776273`. It ships 27 app `.desktop` files (Notes, Office tools, Music, Video, Camera, Contacts,
Calculator, Clock, Settings), 42 DRI drivers, `sysuid`, and `/usr/bin/meego-session` +
`/root/.xinitrc` already built in — so most of the manual work above is unnecessary with it.

Hand-installing apps into the old image is not worth repeating: `calc` and `duicontrolpanel`
resolved cleanly, but `clock` cascaded through five rounds of dependencies
(`libclockwidgets`→`libcontentmanager`→contacts/tracker→`mssf-qt`→`libtracker-sparql`,
`libaccounts-glib`, `libhal`) without converging, and `applauncherd` still had unresolved symbols
after `libcontactswidgets0`. Deploy the 2026-07-10 build instead.
