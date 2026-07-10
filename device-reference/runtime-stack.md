# N9 (RM-696 Harmattan) — runtime process & UI component stack

Captured live from the real device (`ssh n9`). Init system is **Upstart**
(`/etc/init/*.conf`, session jobs under `/etc/init/xsession/*.conf`).
Full dumps: `ps.txt`, `upstart-jobs.txt`.

## Boot / system daemons (run as root, before UI)

| Process | Package | Role |
|---|---|---|
| `/sbin/init` | upstart | init (event-based) |
| `dsme`, `dsme-server` | **dsme** | Device State Management (watchdog, shutdown, bootreason) |
| `mce` | **mce** | Mode Control Entity — display blank, backlight, key/touch, LEDs, orientation policy |
| `ohmd` | **ohm** | resource/policy manager (audio/video/cgroup arbitration) |
| `sensord` | **sensord** | sensor daemon (accelerometer/ALS/proximity) → **orientation source** |
| `profiled` | **profiled** | profile (ringing/silent) daemon |
| `pulseaudio --system` | **pulseaudio** | audio |
| `dbus-daemon --system` | dbus | system bus |

## X + UI session (run as user `user`)

Launch chain: Upstart → `/etc/X11/Xsession` → `xsession/*.conf` jobs.

| Process | Package | Role |
|---|---|---|
| `Xorg` | **xserver-xorg-core** | X server (started with `-nocursor -noreset -novtswitch`) |
| `mthemedaemon` | **libmeegotouch-bin** | shared theme pixmap daemon (MeeGoTouch) |
| `applauncherd.bin` | **applauncherd-launcher** | app preload/launch daemon |
| `invoker` | **applauncherd-invoker** | launches apps through applauncherd (`invoker --type=m …`) |
| `booster-d/-q/-m/-e` | applauncherd-launcher | per-type preinitialized runtime boosters |
| **`mcompositor`** | **mcompositor** | the compositing window manager (NOT matchbox) |
| **`mdecorator`** | **mcompositor** | window decorator (`-software -remote-theme`) |
| **`sysuid`** | **system-ui** | status bar, lock screen, system dialogs, volume, USB, shutdown UI |
| **`meegotouchhome`** | **meegotouchhome-nokia** | home screen / launcher / switcher (`-remote-theme -upstart -graphicssystem meego -prestart`) |
| `devicelockd` | **devicelock** | device lock code daemon |
| `meego-im-uiserver` | **meego-im-uiserver** | Maliit input-method (virtual keyboard) server |
| `mapplicationextensionrunner` | libmeegotouch-bin | runs home-screen widgets (e.g. weather event feed) |
| `ohm-session-agent` | ohm-plugins-misc | session side of ohm |

## Preloaded ("-prestart") Nokia apps (launched idle via invoker)

celluid (**cellular-adaptation-ui**), call-ui, call-history, messaging-ui,
contacts, organiser, camera-ui, grob (gallery), fenix (browser), conndlgs,
applifed, mission-control/mc-dbus-wrapper (telepathy). These are optional for a
minimal UI but show the full session.

## Core MeeGoTouch libraries present (theme + toolkit)

libmeegotouchcore0, libmeegotouchviews0, libmeegotouchextensions0,
libmeegotouchsettings0, libmeegotouchhome0, libmeegotouchevents0,
libmeegotouch-bin, meegotouch-cache-utils,
**meegotouchtheme**, **meegotouchtheme-nokia**, meegotouchtheme-nokia-graphics,
meegotouchtheme-nokia-icons, **system-ui-theme-nokia**,
meego-im-context (Qt input plugin), libmeegoimframework0.

---

## GAP ANALYSIS vs current debos build (`meego-rebuild.yaml`)

### Already installed ✅
`meegotouchhome-nokia`, `meegotouchtheme-nokia`, `meegotouchtheme-nokia-icons`,
`applauncherd`, `xserver-xorg-core`, GL/EGL libs, some apps
(notes/calc/clock/duicontrolpanel).

### MISSING — the real WM & system UI (currently faked with matchbox) ❌
- **`mcompositor`** — real compositing WM + `mdecorator`. Currently
  `matchbox-window-manager` is used as a stand-in; that's why decorations/
  switcher/rotation don't behave like the device.
- **`system-ui`** (`sysuid`) — status bar, lock screen, system dialogs. No
  status bar today without it.
- **`libmeegotouch-bin`** — provides **`mthemedaemon`** (shared theme daemon;
  MeeGoTouch apps expect it running) and `mapplicationextensionrunner`.
- **`meegotouchtheme`** (base, non-Nokia) + **`system-ui-theme-nokia`** — theme
  assets sysuid/mcompositor reference.
- **`devicelock`** (`devicelockd`) — meegotouchhome waits on it in the upstart
  chain; provide it or stub the dependency.
- **`meego-im-uiserver`** + `meego-im-context` — virtual keyboard (no HW kbd on
  N9). Needed for any text entry.

### MISSING — device daemons (needed for correct behavior) ⚠️
- **`mce`** — without it: no backlight/blank policy, and **no orientation
  changes** (mce consumes sensord and drives the ANGLE). This is the likely fix
  for the portrait/rotation WIP — see [[portrait-rotation-wip]].
- **`sensord`** — accelerometer source for orientation (qemu has no sensor, but
  the daemon + a synthetic/keyboard input is how the device rotates).
- **`dsme`**, **`ohm`** + `ohm-plugins-misc`, **`profiled`** — power/resource/
  profile. Many MeeGoTouch bits soft-depend on ohm/dsme D-Bus services.

### Notes for debos on qemu
- Real device uses **Upstart**; our build uses **systemd**. We don't need to
  replicate upstart — just launch the same binaries in the right order via
  `scripts/meego-session` (see [[meego-session-launch]]). Order that works on
  device: mthemedaemon → applauncherd → mcompositor(+mdecorator) → sysuid →
  meegotouchhome. Start mce/sensord/dsme/ohm first if included.
- mcompositor and matchbox both want to be the WM → **conflict**. Switching to
  mcompositor means dropping matchbox from the session.
- `-graphicssystem meego` is the device's Qt graphics system; on qemu we already
  use the software/VirGL profile — keep passing the profile-appropriate flag.

### Suggested apt additions to `meego-rebuild.yaml`
```
mcompositor
system-ui
libmeegotouch-bin
meegotouchtheme
system-ui-theme-nokia
devicelock
meego-im-uiserver
meego-im-context
mce            # + sensord dsme ohm ohm-plugins-misc profiled  (device daemons)
```
Verify each against our apt source's availability; some may need the
`deb_repack.py` dependency-stripping treatment (see [[meego-apps-and-shims]]).
