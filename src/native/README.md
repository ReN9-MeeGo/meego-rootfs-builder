# Native arm64 MeeGo packages

Cross-builds the open-source MeeGo Touch stack as Debian packages for arm64
forky, on top of the Qt 4.8.7 tree from `../qt4`:

    ./build.sh qt4 gconf contextkit libmlocale maliit libmeegotouch \
               libcontentaction mcompositor meegotouchhome \
               qmlog iodata timed sensord qmsystem2 libthumbnailer \
               system-ui duicontrolpanel maemo-meegotouch-interfaces \
               mcompositor-swipe meegotouchhome-nokia

For the Settings app, after those:

    ./build.sh qt-mobility libqtsparql libqtsparql-tracker-extensions \
               libconnsettings profiled libresource libresourceqt \
               libquillmetadata quillimagefilter telepathy-qt \
               meego-closed-compat duicontrolpanel \
               settings-applets controlpanelapplets

That is the dependency order. Debs go to `$WORK/debs` (default
`~/MeeGo/meego-arm64/debs`), logs to `$WORK/build/PKG/build.log`. `-k` resumes
a build without unpacking again. Independent packages can be built in parallel.

| Package | Version | Device (PR1.3) |
|---|---|---|
| libmeegotouch | 0.25.10-1 | 0.25.10-1 |
| mcompositor | 1.1.35-1 | 1.1.35-1 |
| libmlocale | 0.4.4-1 | 0.4.4-1 |
| libcontentaction | 0.1.73 | 0.1.73 |
| contextkit | 0.5.39 | 0.5.41 |
| maliit (client library only) | 0.81.4 | 0.81.7 |
| meegotouchhome | 1.3.2-1 | library 1.3.2-1, Nokia's home app 1.3.3 (closed) |
| qmlog, iodata | 0.10, 0.18 | same |
| timed, sensord (client libraries only) | 2.54, 0.6.44 | 2.54, 0.6.46.1 |
| qmsystem2 (no bme, no sysinfo) | 1.4.3 | 1.4.3 |
| libthumbnailer | 0.1.20 | 0.1.20 |
| system-ui (libnotificationsystem only) | 1.3.2 | 1.3.2-1 |
| duicontrolpanel (app and library) | 0.14.7.1 | 0.14.7.1 |
| controlpanelapplets (open pages) | 0.21.13 | 0.21.13 |
| settings-applets (closed pages and their libraries) | reconstructed | closed |
| meego-closed-compat (stand-ins for closed libraries) | ours | closed |
| maemo-meegotouch-interfaces (calendar only) | generated | 0.3.51-1 |
| mcompositor-swipe | reconstructed | 0.4.30-2 (closed) |
| meegotouchhome-nokia | reconstructed | 1.3.3-1 (closed) |

Each `pkgs/PKG` has `source` (git URL and revision, or a file of Nokia's PR1.2
source DVD with its SHA-1), `patches/` and `debian/`. `dvd-get.py` fetches single
files from the DVD image on SourceForge; without arguments it lists them.

`check-imports.py` compares what an armhf executable uses with our libraries.
Our repos are cloned from https://github.com/ReN9-MeeGo. Some inputs cannot be
fetched by the scripts. Set these variables to where you have them:

| Variable | What |
|---|---|
| `QT4` | the Qt tree built from `../qt4` |
| `NOKIA_DEBS` | directory with Nokia's PR1.3 packages (theme files, styles, schemas) |
| `HARMATTAN_SDK` | `usr/include` of the Harmattan sysroot in Nokia's Qt SDK |
| `GCONF_SRC` | Debian's gconf 3.2.6-8 source files |
| `TELEPHONY_HEADERS`, `IM_APPLET_SRC`, `SYSTEMUI_SRC` | our repos that are not published yet; needed by `meego-closed-compat` and `controlpanelapplets` |

`nokia-home/` compiles and starts the reconstructed Nokia home app; see
`notes/arm64-nokia-home.md`.

## 64-bit and arm64 traps

- `#ifdef __arm__` picks device behaviour (theme daemon, touch panning, no
  cursor), so the patches add `__aarch64__`. Panning is the exception: Debian's
  Qt gives mouse events for a touchscreen, so arm64 uses the mouse recognizer.
- Qt 4.8 drops hidden items from layouts, Qt 4.7 kept them. The home app's pages
  need the old way (`src/qt4/patches/layout-keeps-hidden-items.patch`).
- Harmattan's Qt fetched XI2 event data before the event filters, Debian's does
  not, so the swipe plugin fetches it itself.
- Xlib passes 32-bit properties as `long`; xcb and the wire use 32 bits. Code
  that mixed `CARD32`, `Atom` and `XWMHints` with either is patched.
- The CSS cache holds raw structs, so arm64 uses `/var/cache/meegotouch-arm64`.
- Libraries and plugins live in `/usr/lib/aarch64-linux-gnu`. armhf plugins
  (applets, status menu extensions) cannot be loaded by these binaries.

## Settings app

Arm64 plugins are in `/usr/lib/aarch64-linux-gnu/duicontrolpanel/applets`. The
`.desktop` files stay in `/usr/lib/duicontrolpanel`. Styles, schemas and scripts
are taken from Nokia's packages at build time by `nokia-data.sh` (`NOKIA_DEBS`).

The fixes of Nokia's bugs and other improvements are in the reconstructed sources,
behind `#ifdef NON_MATCHING`. These packages define it; without it the sources
stay byte-matching. Only the 64-bit changes are patches, in
`pkgs/{duicontrolpanel,settings-applets}/patches`.

Nokia's shared styles give many sizes in pixels of the N9. `scripts/theme-px-to-mm.py`
turns them into mm when the rootfs is built (10 px = 1 mm at 254 ppi), and
libmeegotouch scales image corners and slider images with the ppi.

`pkgs/settings-applets/wlaniaptype` is the Wi-Fi plugin of the internet page
(`/usr/lib/aarch64-linux-gnu/conniaptype`). It is written after Nokia's closed
`libwlaniaptype.so` and is not byte-matching. The armhf connection dialogs
(`conndlgs`) still need Nokia's armhf plugin.

Known limits:

- Battery level and times: `libqmsystem2` is built without Nokia's bme, so the page shows 0 %.
- No certificates page (needs the closed `libaegis_certman_ui`); WAPI lists no certificates.
- Wallpaper cannot open the gallery picker; the contact and content pickers are stubs.
- My Nokia is unsupported and sends no SMS.
- `/usr/bin/conndlgs` and the status menu extensions are still armhf, so Sounds has no profile and volume bar.
- Text input shows no rows from the keyboard plugins (Swype, error correction): those are armhf.
- QML pages work, but `com.nokia.meego` (Qt Components) is not built for arm64, so pages that import it show an error.
- `categoryPage` over D-Bus shows a black page for a category with a single page (Sounds), as on the N9. Tapping it in the app works.
- Device lock has no page of the remote lock service, which Nokia closed.
- Pages that belong to armhf apps (calendar, contacts, gallery, videos) cannot be loaded.

## Test

`test/run.sh app|comp|home` installs the debs in a container and runs them
under qemu and Xvfb with Nokia's theme. Build `test/Containerfile` as
`localhost/meego-test-forky` first. Output: `$WORK/test/MODE`.

The open home screen names wallpaper and launch bar images that Nokia's theme
does not have; libmeegotouch draws missing images solid red. The test makes
stand-ins.

## Rootfs for Ubuntu Touch on the Titan 2 Elite

    rootfs/build-rootfs.sh            # base image + our debs -> $WORK/rootfs/*.tar.gz
    rootfs/test-rootfs.sh             # boot it under qemu + Xvfb, pan, swipe, open apps
    rootfs/install-ut.sh phablet@HOST # unpack as ~/meego-arm64, add ~/meego-arm64-run

The home app, compositor, swipe plugin and theme daemon are arm64. Nokia's
prebuilt apps stay armhf. UT itself is not changed.

For the GPU put `mesa-arm64-x11.tar.xz` and `mesa-armhf-x11.tar.xz` in
`$WORK/mesa` (kbase Mesa in `/opt/mesa-kbase-csf`, arm64 in
`lib/aarch64-linux-gnu`). Mesa branch `kbase-csf-26.3`, meson options
`-Dplatforms=x11 -Dgallium-drivers=panfrost,softpipe -Dgbm=enabled -Dglx=disabled`.
The phone also needs `~/Xwayland-kbase` and `~/mesa-kbase-csf`; without them
`~/meego-arm64-run` draws in software.
