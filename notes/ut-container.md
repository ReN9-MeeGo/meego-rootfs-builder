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
  The window is fullscreen at 1080x1200 over Lomiri's panel: Xwayland drops
  `-fullscreen` without wp_viewporter, so the touch-focus shim sends
  `xdg_toplevel.set_fullscreen` itself (`XWL_FULLSCREEN`, default on in
  meego-ut-run) and hands Xwayland 0x0 configures so the root keeps its
  `-geometry` (Lomiri briefly configures 1080x1137 while focus settles).
  `MEEGO_FULLSCREEN=0 MEEGO_GEOMETRY=1080x1137` plus target Y=1137 is the
  old windowed mode.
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

## GPU (kbase Panfrost Mesa)

`MEEGO_GPU=comp` (GL mcompositor, raster apps) or `MEEGO_GPU=full` (device
GL profile) in the environment of `meego-ut-run` (e.g.
`systemd-run --user --unit=meego --collect --setenv=MEEGO_GPU=comp ~/meego-ut-run`)
renders on the Mali-G615 through the Panfrost-on-kbase Mesa (buildvm
`~/UT/mesa/mesa-csf`, branch `kbase-csf-26.3`). Without it, everything stays
software as before.

- Lomiri offers only `android_wlegl` and `wl_shm`, so UT's Xwayland (`-shm`)
  has no glamor and no DRI3, and mcompositor's texture-from-pixmap
  (`EGL_KHR_image_pixmap` over DRI3) cannot work. GPU mode runs our patched
  Xwayland 23.2.6 instead (`~/Xwayland-kbase`; patch
  `buildvm:~/UT/mesa/patches/xwayland-23.2.6-glamor-wlegl-kbase.patch`, from
  the Q25 work): glamor on GBM on `card0` (mediatek-drm, kmsro) rendering on
  `/dev/mali0`, window buffers allocated from hybris gralloc and posted with
  `android_wlegl`. It runs on the host with `LD_LIBRARY_PATH=~/mesa-kbase-csf/lib`
  (aarch64 Mesa); the container gets `/dev/mali0` and `/dev/dri` and the armhf
  Mesa in `/opt/mesa-kbase-csf`.
- Lomiri on 26.04 rejects `DESKTOP_FILE_HINT=lomiri` ("desktop file could not
  be found"); Xwayland runs without it.
- Mesa fixes this needed (on top of the kbase-g57 ports): dma-buf caps on
  kbase (else GBM import is ENOSYS and GBM silently falls back to software);
  frame finish before present (no implicit sync); CPU maps of imports through
  the exporter (the kbase mapping SIGBUSes); re-export of imported dma-bufs
  (every Xwayland pixmap is an imported gralloc buffer, DRI3
  BuffersFromPixmap needs it back); `card0` has no render node, which made EGL
  treat it as a PRIME GPU and drop `EGL_KHR_image_pixmap`.
- **mcompositor bug** behind the black swipe/minimise animations:
  `MGLResourceManager::initVertices()` sets the `matProj` uniform only on the
  built-in shaders; effect programs from `installPixelShader()` (the desktop
  dim effect the swipe extension applies) keep an all-zero matrix and draw
  nothing. `src/mcompositor-matproj` (`/usr/lib/libmcompositormatproj.so`,
  preloaded into a GL mcompositor by `meego-session`) sets the same projection
  when such a program is used. The installed libmcompositor (1.1.35-1+0m8)
  has the same code (checked in the disassembly). It presumably worked on the
  N9 because every program shares one vertex shader object and SGX-era
  drivers kept uniform values with the shader, not per program (unverified).
- Client pixmaps (`XCreatePixmap`, e.g. sysuid's shared status bar pixmap)
  were glamor textures without a gbm bo, so DRI3 could not export them and
  mcompositor's status bar texture failed: no status bar in animations. The
  Xwayland patch now moves such a pixmap into a gbm/gralloc one on first
  export (like Xorg's `glamor_make_pixmap_exportable`) and finishes glamor
  rendering before handing out fds.
- Qt's MeeGo shader-binary cache lives in host SysV shared memory (bwrap
  does not unshare IPC) and is keyed by source only: after switching profiles
  or drivers, `ipcrm -M 0x513b8a7a` with the session stopped, or shaders link
  empty ("no shaders attached").
- Corrupted icons / list entries on tap-and-hold (fixed, Mesa 74a4d024254): the
  Mali here is not IO coherent and gralloc's dma-bufs are CPU-cached; kbase
  maps an import for the GPU once at import time with no cache maintenance,
  so glamor's small CPU uploads (pressed states) reached Lomiri/mcompositor
  as stale cache lines. Panfrost now brackets direct maps of kbase imports
  with `DMA_BUF_IOCTL_SYNC`. X screenshots (glamor readback through the same
  cached mapping) never showed it; only the GPU side did.
- `MEEGO_GPU=full` works (2026-11-26): Qt's meego graphicssystem needs
  `EGL_KHR_lock_surface2` for live pixmaps (sysuid's shared status bar);
  Mesa has none, sysuid exited. `src/egl-locksurface`
  (`/usr/lib/libegllocksurface.so`, preloaded in `full` only) advertises it
  and emulates a lock with XGetImage/XPutImage on the pixmap. Home, sysuid,
  apps and mcompositor all render on the GPU there.
- `MEEGO_HOME_GL=1` with `comp`: meegotouchhome on GL, other clients raster.
  A raster home reads every switcher thumbnail back with XGetImage (thousands
  of glamor readbacks per second, each stalling the GPU); GL home textures
  them.
- Animations hold an X server grab, so X screenshots miss them. Debugging:
  `MEEGO_MC_PRELOAD=/usr/lib/libswapdump.so` (`src/gl-swapdump`) dumps
  mcompositor's frames and GL state; `scripts/anim-probe.py` taps, drags
  (XTest; the swipe plugin accepts it) and minimises without a finger.
- Known gaps: `card0` dumb-buffer dma-bufs cannot be CPU-mapped (vendor
  mediatek-drm refuses mmap), so `glReadPixels` on a GPU window fails; the
  last frame of each animation reads back black (possible one-frame flash,
  unchecked). Apps do show the status bar; Documents has none because it
  runs fullscreen.

## Battery (bme-shim)

On Harmattan every battery reader goes through Nokia's closed `bme` over
libbmeipc: QmBattery (libqmsystem2, used by sysuid's charging and low-battery
logic) and `context-battery` (`battery-1.so`, the `Battery.*` ContextKit keys
behind the status-bar indicator). The shipped `bme_RX-71` drives the N9's
bq27521/twl5030 chips directly, so it is useless here. `src/bme-shim`
(`/usr/sbin/bme-shim`, started by `meego-session-ut`, log in
`/tmp/bme-shim.log`) speaks the same protocol from `/sys/class/power_supply`.
It refreshes on power_supply uevents (netlink works because bwrap does not
unshare the net namespace) and on a 30 s timer. The wire protocol and the
`stat[]` layout are documented at the top of `bme_shim.c`; they were reversed
from DFL61 `libbmeipc.so.0`, `bme_RX-71`, `bmestat`, `battery-1.so` and
`libqmsystem2`.
- Test against Nokia's client: `bmestat` inside the container prints the
  shim's stat. `bme-shim -p` prints the same without a server.
  `bme-shim -s DIR` reads a fake power_supply tree.
- `/tmp/.bmeevt` holds 4 u32 counters (charge, charger, batmon, system),
  rewritten in place. Clients that start before the server create it 0444,
  so the shim `chmod`s it first, like the real bme.
- Titan specifics: `battery` reports `charge_full_design` 10x too small
  (403000), so the learned `charge_full` is used instead. The charger shows
  up as `mtk-*-charger` (type Unknown) going `online`, plus `primary_chg`
  of type `USB_DCP`.
- Verified 2026-11-26: the status-bar icon follows level changes live, and
  sysuid re-queries the stat on charger plug and unplug events. Not seen: the
  sysuid low-battery banner (state LOW at 8% did not show one; unchecked
  whether it needs mce). Not covered: mce's `libbattery.so` listens for
  `com.nokia.bme.signal` D-Bus signals, which the shim does not emit (mce
  does not run in the container).

## Orientation (N9 angles on a portrait-native panel)

libmeegotouch handles portrait-native targets: `MDeviceProfile::orientationFromAngle`
calls angle 0 portrait when the target is taller than wide (Titan2Elite
1080x1200, ZinwaQ25 720x721; Harmattan's 0.25.9 binary matches the source).
Harmattan apps don't: call-history, call-ui, messaging-ui, sysuid, mdecorator
and libmeegotouchhome call `MWindow::setOrientationAngle(M::Angle270)` to mean
"portrait", which is landscape here, so they came up sideways.
`src/morientation-compat` (`/usr/lib/libmorientationcompat.so`, preloaded by
`meego-session-ut` and `meego-session-device`) treats angles set from outside
libmeegotouchcore as N9 angles and turns them +90 when the profile's angle 0
is portrait; on landscape-native targets it does nothing. libmeegotouchcore's
own tracker already speaks device angles, so its calls pass through.
`MORIENTATION_COMPAT_DEBUG=1` logs every call with its caller. On the Q25,
`setup-orientation-device.sh`'s `-fixed-orientation 0` agrees with it and may
now be redundant (untested there); it never reached D-Bus-started apps.

- **Two `libgconf-2.so.4`.** Harmattan's `libgconf2-6` (GConf 2.16 client)
  can't talk to Debian's gconfd. Binaries with `RPATH /usr/lib` (call-ui,
  call-history) load it whenever applauncherd hasn't already mapped Debian's,
  read no `/meegotouch/target/name` and fall back to the N9 `Default` target
  (854x480, landscape). `packages-extra` now has a same-version
  `libgconf2-6` shim depending on `libgconf-2-4`.
- Verified 2026-11-26: Phone, call-ui and sysuid windows all at angle 0, the
  dialer upright and full screen. Open: in `MEEGO_GPU=full` the dialer's
  keypad glyphs are corrupted and the call button is missing (fine in
  software mode).

## Telephony (telepathy-ring on the host's ofono)

Harmattan's own telepathy-ring talks to Nokia's closed CSD over ISI, so it
is replaced by Sailfish's ofono one (`src/telepathy-ring`: `build.sh` builds
upstream 53a2452 plus a patch making libngf and libdbusaccess optional, in a
bookworm armhf chroot, into `ut-overlay/usr/lib/telepathy`). It runs against
UT's ofono on the host system bus. Harmattan's call-ui, messaging-ui,
commhistoryd, libcallui and libmessaging hardcode the MC account
`ring/tel/ring`; `meego-session-ut` seeds it once from
`/usr/share/meego-ut/mc-accounts.cfg` (`param-modem=/ril_0`, the Titan has
`/ril_0` and `/ril_1`). Logs: `/tmp/telepathy-ring.log`,
`/tmp/mission-control.log`.

- **libdbus can't log in to the host bus from the container.** Its
  `AUTH EXTERNAL` sends the namespaced uid (1000), the host daemon sees 32011
  and `Hello` never gets a reply. GDBus works (it sends no uid). `meego-ut-run`
  starts `ut-host/hostbus-relay` (`src/hostbus-relay`) on the host, listening
  on the container's `/tmp/hostbus.sock`: it rewrites the uid to its own,
  answers `NEGOTIATE_UNIX_FD` with `ERROR` and then splices bytes. Ring gets
  `DBUS_SYSTEM_BUS_ADDRESS` pointing there; no source patch is needed since
  everything ring does on the system bus is ofono (tones need ngfd, which is
  not there).
- **UT's AppArmor attaches by path.** `/etc/apparmor.d/usr.lib.telepathy`
  covers `/usr/lib/telepathy/mission-control-5` and
  `/usr/lib/telepathy/telepathy-*`. Inside bwrap the container's binaries
  have the same paths, get confined and die with SIGSEGV at exec: no ld.so
  output, gdb says "during startup", dmesg shows `file_mmap` DENIED. The
  wrappers in `/usr/lib/meego-ut` start them through
  `/lib/ld-linux-armhf.so.3` instead. Any other binary whose path matches a
  UT profile will hit the same thing.
- **MC.** Harmattan's `osso-mission-control` AccountManager service runs
  `mc-dbus-wrapper`, which starts MissionControl5 and waits; Debian's
  MissionControl5 service waits for AccountManager. Both now run the
  `mission-control-5` wrapper. Harmattan's MC 5.8 plugins
  (`mcp-ring-tel-ring`, `mcp-omc-channel-policy`, `mcp-calls-exit-flightmode`)
  crash MC 5.16, so it loads plugins from the empty
  `/usr/lib/meego-ut/mc-plugins`.
- dbus-daemon caches `.service` files: `ReloadConfig` after changing them.
- Verified 2026-11-26: MC brings `ring/tel/ring` up to Connected on `/ril_0`;
  the connection offers StreamedMedia (and conference) and Text/SMS channels.
  No SIM in the phone, so no real call or SMS yet. Ring logs "A handler is
  already registered for /voicecallagent" (unchecked). Nothing starts MC at
  session start yet. UT's own telephony-service keeps running too.

## Audio (host PulseAudio + audio-shim)

The host's PulseAudio 17 already owns the Android audio HAL through
module-droid, so the container does not run a server. Its apps are clients of
the host PA: `meego-ut-run` binds `$XDG_RUNTIME_DIR/pulse` to
`/run/host-pulse` and the cookie to `/run/host-pulse-cookie`, and sets
`PULSE_SERVER`/`PULSE_COOKIE`. Those `--setenv`s must come after
`--clearenv`, because bwrap applies options in order. The rootfs has Debian's
libpulse 16, and plain cookie auth works through the userns because PA reads
the peer uid from the socket.

UT sets volume per role in module-stream-restore
(`sink-input-by-media-role:multimedia|alert|alarm|phone`) and leaves the sinks
at 100%. A stream without a role is not affected by Lomiri's volume keys. So
`meego-session-ut` exports `PULSE_PROP=media.role=multimedia`, which apps can
override.

The N9 got these from ohm and Nokia's PA modules; `src/audio-shim`
(`/usr/sbin/audio-shim`, log `/tmp/audio-shim.log`) stands in for them:
- `org.maemo.resource.manager` on the container system bus grants every
  libresource request (sysuid's volume-key ScaleButton, media players).
  Harmattan's libresource 0.28 sends `register` without the app_id string
  that later versions have, so the shim reads the calls raw. The bus policy is
  `etc/dbus-1/system.d/meego-ut-audio.conf`; ohm.conf lets only root own it.
- `com.Nokia.MainVolume1` (`/com/meego/mainvolume1`: StepCount,
  CurrentStep, StepsUpdated) on PA's p2p D-Bus address, which the volume
  extensions hardcode as `unix:path=/var/run/pulse/dbus-socket`
  (`PULSE_DBUS_SERVER` overrides it). 21 steps map linearly to the
  stream-restore `multimedia` entry. That is the same scale Lomiri's indicator
  uses, and Lomiri also controls that entry while media plays; when idle,
  Lomiri shows `alert`. While the droid card is on a call profile
  (`voicecall`, `communication`), the shim uses the `phone` entry instead.
  The extensions send `Core1.ListenForSignal` with no interface field, which
  GDBus' object dispatch rejects, so a connection filter answers it.
- Verified 2026-11-26: playback from the container is audible. The status
  menu's Volume slider shows the host value, and tapping it changes the host
  entry. An open menu does not redraw on an external change, but the new
  value shows on the next open.

### Feedback (ngfd)

Ringtones, alerts and other N9 feedback events come from Sailfish OS ngfd
1.4.13 (`src/ngfd/build.sh` -> `packages-extra/ngfd_1.4.13+meego1_armhf.deb`)
instead of Harmattan's 0.59. The two are the same code line and speak the
same D-Bus protocol. Sailfish's ngfd has a plugin API and haptics plugins
(ffmemless, droid-vibrator), and it decodes with GStreamer 1.0. 0.59 could
only vibrate through the N9's Immersion chip.
- The deb carries the N9's event definitions (`ngf-settings-rx71`) in
  place of Sailfish's (`assemble-config.sh`). The only rename needed was
  tonegen: Harmattan pattern 79 (RFC 4733 call waiting) becomes
  `type=indicator`, `pattern=wait`, `dbm0`. The N9's system sound levels
  and stream-restore roles are kept.
- libprofile: Sailfish profiled's headers against Harmattan's
  `libprofile.so.0` (same API, no Harmattan dev package). The stream-restore
  plugin needs ohm-plugins-misc's `ohm-ext/route.h` (header only).
- Apps call `com.nokia.NonGraphicFeedback1`, which ohm's notification proxy
  owned on the N9 (and still does on Sailfish). Patch 0001 makes ngfd own it
  too when it is free.
- ngfd stops a client's events when the client disconnects, so test with a
  client that stays connected (`src/ngfd/ngf_play.c`); `gdbus call` hears
  nothing.
- The stream-restore plugin sets per-event volumes through PA's own D-Bus API
  (`org.PulseAudio.Ext.StreamRestore1`), not libpulse. audio-shim holds the
  default address, so `meego-ut-run` relays the host PA's `dbus-socket`
  (`hostbus-relay` with a second argument; the uid rewrite is needed here too)
  to `/tmp/host-pulse-dbus.sock`, and ngfd gets `PULSE_DBUS_SERVER` for it.
- `meego-session-ut` starts the session bus itself before ngfd (the profile
  plugin needs it); `meego-session` keeps an existing one.
- Verified 2026-11-27: the `sms` event plays the profile's `Message 1.mp3`
  through the host PA, as stream `x-meego-ringing-volume` at the profile
  ringer volume.
- Vibration: not yet. The Titan has no force-feedback input device; its
  vibrator is `/sys/class/leds/vibrator`, run by UT's hfd-service
  (`com.lomiri.hfd` on the host system bus). Plan: a small ngfd plugin calling
  hfd through hostbus-relay.
- Installing into the rootfs by hand with `~/rootsh.sh apt-get` needs
  `-o APT::Sandbox::User=root` (no setgroups in the userns).

Not done yet:
- Call audio: UT's telepathy-ofono switches the droid card to `voicecall`
  itself (its PulseAudio engine) for any ofono call, so routing should
  follow without us. The speaker/earpiece toggle and mute in Harmattan's
  call-ui go through ohm/Nokia interfaces that are not mapped yet. Not
  tested: there is no SIM.
- sysuid's call/media volume-bar mode listens on `/com/nokia/policy/volume_mode`,
  which nobody emits. Volume keys never reach Xwayland; Lomiri handles them.
- The libresource shim grants everything and does no preemption (the host's
  module-role-cork still corks multimedia for phone/alarm roles).

## Status

Home screen, launcher, status bar and apps run (software rendering). Taps,
edge swipes (bottom: away, top: close) and panning work. UI scaled through the
`Titan2Elite` target (ppi 500) and mm fonts. Titan theme overrides in
`device-overlay/titan2-elite/usr/share/themes/blanco/meegotouch/`:
- `constants.ini`: N9 px sizes (status/navigation bar heights, spinners,
  checkbox) as mm, px / 10. The 72px dock cut off the edit-mode toolbar.
- `meegotouchhome/style/meegotouchhome.css`: 10.4 mm launcher cells for 5
  columns, 2.0 mm side padding to centre them (Harmattan flows fixed-size
  cells left-aligned; the N9's 4 x 11.2 mm left an empty strip); 4.0 mm top
  padding for the camera cutout, 3.0 mm bottom for the rounded corners.
  Switcher thumbnails sized in px to the screen's aspect (1080 x 1131 after
  the cropped status bar): detail 2 x 2 page of 486 x 509, overview 3 x 3 of
  320 x 335, edge to edge. Stock N9 sizes stretched apps to 0.59 of their
  width. Theme mm come out at ~484 ppi here, hence px.
- `sysuid/style/sysuid.css`: stock blanco plus generated mm sizes for every
  status indicator (they defaulted to PNG pixel size; `use-icon-size: false`
  + mm size scales them; 90% of N9 size keeps the battery clear of the
  camera cutout), and 3 mm insets for the panel's rounded corners.
  sysuid lays the portrait status bar out at the screen *height* (the N9's X
  screen is natively landscape), 1200 px here of which 1080 show, so the
  right padding carries another 6.1 mm.
`scripts/hide-desktop-entries.sh` adds `NotShowIn=X-MeeGo;` to the xterm and
python3.x entries. Open: the clock looked stale once (unchecked). GPU
rendering: see below; with `MEEGO_GPU=comp` the launch, minimise and swipe
animations show live windows.
