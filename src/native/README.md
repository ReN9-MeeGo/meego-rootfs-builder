# Native arm64 MeeGo packages

Cross-builds the open-source MeeGo Touch stack as Debian packages for arm64
forky, on top of the Qt 4.8.7 tree from `../qt4`:

    ./build.sh qt4 gconf contextkit libmlocale maliit libmeegotouch \
               libcontentaction mcompositor meegotouchhome \
               qmlog iodata timed sensord qmsystem2 libthumbnailer \
               system-ui duicontrolpanel maemo-meegotouch-interfaces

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
| duicontrolpanel (library only) | 0.14.7.1 | 0.14.7.1 |
| maemo-meegotouch-interfaces (calendar only) | generated | 0.3.51-1 |

Each `pkgs/PKG` has `source` (git URL and revision, or a file of Nokia's PR1.2
source DVD with its SHA-1), `patches/` and `debian/`. `dvd-get.py` fetches single
files from the DVD image on SourceForge; without arguments it lists them.

`check-imports.py` compares what an armhf executable uses with our libraries.
`nokia-home/` compiles and starts the reconstructed Nokia home app; see
`notes/arm64-nokia-home.md`.

## 64-bit and arm64 traps

- `#ifdef __arm__` picks device behaviour (theme daemon, touch panning, no
  cursor), so the patches add `__aarch64__`.
- Xlib passes 32-bit properties as `long`; xcb and the wire use 32 bits. Code
  that mixed `CARD32`, `Atom` and `XWMHints` with either is patched.
- The CSS cache holds raw structs, so arm64 uses `/var/cache/meegotouch-arm64`.
- Libraries and plugins live in `/usr/lib/aarch64-linux-gnu`. armhf plugins
  (the swipe extension, applets) cannot be loaded by these binaries.

## Test

`test/run.sh app|comp|home` installs the debs in a container and runs them
under qemu and Xvfb with Nokia's theme. Build `test/Containerfile` as
`localhost/meego-test-forky` first. Output: `$WORK/test/MODE`.

The open home screen names wallpaper and launch bar images that Nokia's theme
does not have; libmeegotouch draws missing images solid red. The test makes
stand-ins.
