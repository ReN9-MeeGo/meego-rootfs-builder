# Running MeeGo on Ubuntu Touch in a container (Titan 2 Elite)

Set up 2026-11-23 on the Unihertz Titan 2 Elite: UT on Ubuntu 26.04, MT6878,
1080x1200 panel, `ssh phablet@titan2elite` (Tailscale). Nothing on the UT side
is modified; MeeGo runs next to Lomiri as an app-like window.

## Layout

- The generic armhf rootfs (`output/debian-meego-bookworm-armhf.tar.gz`) is
  unpacked as phablet into `~/meego`. armhf runs natively (CONFIG_COMPAT).
- `scripts/meego-ut-run` (host side, copied to `~/meego-ut-run`) starts a rootful
  Xwayland on `:1` as a Lomiri client, then the session in an unprivileged
  bubblewrap container as rootfs uid 1000.
- `/usr/bin/meego-session-ut` (in the rootfs) starts a system bus and runs
  `meego-session` with the software profile.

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
- **Timezone.** UT's `/etc/localtime` is `writable/localtime`; resolve it with
  `readlink -f` and pass `TZ`.

## Status

Home screen, launcher grid and status bar render (software). Open: tapping does
not launch apps, the UI is N9-pixel-sized on a 1080px panel, and GPU rendering
waits for the kbase CSF Mesa port.
