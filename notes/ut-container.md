# Running MeeGo on Ubuntu Touch in a container (Titan 2 Elite)

Set up 2026-11-23 on the Unihertz Titan 2 Elite: UT on Ubuntu 26.04, MT6878,
1080x1200 panel, `ssh phablet@titan2elite` (Tailscale). Nothing on the UT side
is modified; MeeGo runs next to Lomiri as an app-like window.

## Layout

- The generic armhf rootfs (`output/debian-meego-bookworm-armhf.tar.gz`) is
  unpacked as phablet into `~/meego`. armhf runs natively (CONFIG_COMPAT).
  `device-overlay/titan2-elite` is copied over it by hand (not in the recipe):
  the `Titan2Elite` meegotouch target, mm-sized Blanco fonts and the
  mcompositor swipe edge width.
- `scripts/meego-ut-run` (host side, copied to `~/meego-ut-run`) starts a rootful
  Xwayland on `:1` as a Lomiri client, then the session in an unprivileged
  bubblewrap container as rootfs uid 1000. `ut-host/libxwayland-touchfocus.so`
  goes next to it (`~/libxwayland-touchfocus.so`).
- `/usr/bin/meego-session-ut` (in the rootfs) starts a system bus, sets up the
  input shims and runs `meego-session` with the software profile.

```sh
systemd-run --user --unit=meego --collect ~/meego-ut-run   # start
systemctl --user stop meego                                # stop
```

Logs: `~/.cache/meego/{xwayland,session}.log`; the container's `/tmp` is
`~/.cache/meego/tmp`, so the per-daemon logs are there too.

## Traps

- **Xwayland and hybris.** Xwayland links libEGL, which is libhybris on UT. An
  ssh shell lacks the session's `GLIBC_TUNABLES=glibc.rtld.optional_static_tls`
  and `LD_PRELOAD=libtls-padding.so`, and Xwayland dies with "cannot allocate
  memory in static TLS block". `meego-ut-run` imports them from
  `systemctl --user show-environment`, and runs Xwayland with
  `EGL_PLATFORM=wayland -shm` like UT's own `Xwayland.lomiri` wrapper.
- **No fullscreen.** Mir has no `wp_viewporter`, so `-fullscreen` is ignored.
  The window is sized to what Lomiri leaves below its 63px panel: 1080x1137.
- **`DESKTOP_FILE_HINT=lomiri` breaks it** on this Lomiri ("could not connect to
  wayland server"); leave it unset, unlike the older Lomiri on the Q25.
- **`--clearenv`** on bwrap: the Lomiri session env (`QT_QPA_PLATFORM`,
  `DBUS_SESSION_BUS_ADDRESS`, `XDG_RUNTIME_DIR`, the TLS preload) must not leak in.
- **dbus and AppArmor.** The host kernel has AppArmor, `/sys` is read-only in the
  container, and dbus-daemon refuses to start while querying the policy.
  `ut-overlay/etc/dbus-1/*/zz-no-apparmor.conf` turns mediation off.
- **sysuid** hits libdbus "connection != NULL" assertions for the missing
  Harmattan services and aborts; `DBUS_FATAL_WARNINGS=0` keeps it running.
- **applauncherd** refuses invoker without an Aegis token: `libcredsstub.so`.
- **Timezone.** UT's `/etc/localtime` is `writable/localtime`; resolve it with
  `readlink -f` and pass `TZ`.

## Touch input

MeeGo expects the N9's X input stack (mtdev/mtev driver). Xwayland's touch
device differs in every detail MeeGo looks at, so it takes shims at three
levels. All of this would go away with a swipe extension and a Qt input path
written for XI 2.2 touch.

1. **Taps dropped at random** (`src/xwayland-touchfocus`, host Xwayland).
   Lomiri delivers every `wl_touch` event, but Xwayland routes the pointer
   events it emulates from touch through its `wl_pointer` focus, and Mir only
   gives a touch-only phone pointer focus as a side effect of some edge
   gestures. Until then clients get a bare XI `DeviceChanged` and nothing else.
   The shim calls Xwayland's own `wl_pointer.enter` handler on touch down.
2. **Swipe extension** (mcompositor, `libnokiaswipeextension`), via
   `src/xi2-touch-abs` and `libstrncmphook.so`:
   - it only accepts an input device named "Atmel*" (strncmp hook, with
     `TOUCHSCREEN_DEVICE_NAME` set to Xwayland's touch device);
   - it reads the master pointer's XI2 valuators: with "Abs MT Position" labels
     it needs an "Abs MT Tracking ID" axis (missing), otherwise it takes
     valuators 0/1 as "Rel X/Y" pixels, but Xwayland sends 0..65535. The shim
     relabels to Rel X/Y, adds them when the master pointer has none yet at
     startup, and rewrites the values to root pixels;
   - edge zone `swipe-width` is 12px (N9); 36px in
     `~/.config/mcompositor/new-mcompositor.conf`.
3. **Panning in apps** (Harmattan Qt 4.7.4 XI2 multitouch; libmeegotouch uses
   `MPanRecognizerTouch` on ARM, so no QTouchEvents means no panning). Qt
   (`QETWidget::translateXI2Event`, `qt_init`):
   - enables multitouch only if the master pointer's source device has the XI
     property "Max Contacts" (INTEGER, format 8) at startup;
   - reads "Abs MT Position X/Y" as pixels and "Abs MT Tracking ID" as an index
     into its touch points (-1 crashes it); a release carries no tracking ID.
   The shim (in every process but mcompositor) presents the master pointer as
   that device, answers "Max Contacts" = 1, and adds tracking ID 0 to presses
   and motion.

Debugging: `systemd-run ... --setenv=MEEGO_TRACE=1 ~/meego-ut-run` logs the
Wayland input Xwayland gets (`wayland-input.log`), the X and XI2 events each
MeeGo process gets (`tmp/xevent-trace.<pid>.log`) and the Qt input and gesture
events it delivers (`tmp/qevent-trace.<pid>.log`). An armhf gdb (Debian
bookworm debs) can attach from the host with
`nsenter -t <pid> -U -m --preserve-credentials`; never kill it with -9 while
attached (its breakpoints stay in the process).

## Status

Home screen, launcher, status bar and apps run (software rendering). Taps,
edge swipes (bottom: away, top: close) and panning work. UI scaled through the
`Titan2Elite` target (ppi 500) and mm fonts. Open: launcher grid keeps 4
columns of N9 width (empty strip on the right), px-sized status bar icons,
the clock looked stale once (unchecked), XTerm placeholder icons. GPU
rendering waits for the kbase CSF Mesa port.
