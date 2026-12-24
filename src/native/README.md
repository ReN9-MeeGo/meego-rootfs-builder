# Native arm64 MeeGo packages

Cross-builds the open-source MeeGo Touch stack as Debian packages for arm64
forky, on top of the Qt 4.8.7 tree from `../qt4`:

    ./build.sh qt4 gconf contextkit libmlocale maliit libmeegotouch \
               libcontentaction mcompositor meegotouchhome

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
| meegotouchhome | 1.2.2 | library 1.3.2, Nokia's home app 1.3.3 (closed) |

Each `pkgs/PKG` has `source` (git URL and revision), `patches/` and `debian/`.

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
