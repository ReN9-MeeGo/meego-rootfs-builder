# Nokia's home app on arm64

State of 2026-12-25. The app is the reconstruction in `~/MeeGo/meegotouchhome-nokia-match`
(368206b), read only here.

## Result

All 146 units (44 sources, the rest moc and mgen output) compile for arm64 without source
changes and link against our debs. `ldd -r` reports nothing missing. Under qemu, Xvfb and
mcompositor the app starts, becomes the active window and draws the launcher grid.

    cd src/native
    WORK=~/MeeGo/meego-arm64-home ./nokia-home/nokia-home.sh compile
    WORK=~/MeeGo/meego-arm64-home ./nokia-home/nokia-home.sh run

## Sources

Nokia's PR1.2 source DVD (30.2012.03-5) is on sourceforge.net/projects/harmattan. It has every
library that was thought closed, except maemo-meegotouch-interfaces. The tarballs match the
SHA-1 in their .dsc; the .dsc signatures were not checked.

"Uses" is the number of functions the app calls, from its undefined symbols.

| Library | Uses | arm64 package | PR1.3 device | Source |
|---|---|---|---|---|
| libmeegotouchhome.so.1 | 226 | 1.3.2-1 | 1.3.2-1 | Gitorious tag 1.3.2-1 |
| libthumbnailer.so.0 | 2 | 0.1.20 | 0.1.20 | DVD |
| libmaemomeegotouchcalendarinterface.so.1 | 2 | 0.3.51, generated | 0.3.51-1 | none, see below |
| libnotificationsystem.so.1 | 21 | 1.3.2 | 1.3.2-1 | DVD, system-ui 1.2.24-2 |
| libqmsystem2.so.1 | 4 | 1.4.3 | 1.4.3 | DVD |
| libtimed.so.0 | 0 | 2.54 | 2.54 | DVD |
| libduicontrolpanel.so.0 | 2 | 0.14.7.1 | 0.14.7.1 | DVD |
| libcontentaction.so.0 | 5 | 0.1.73 (had it) | 0.1.73 | sailfishos git |
| libcontextsubscriber.so.0 | 5 | 0.5.39 (had it) | 0.5.41 | sailfishos git; 0.5.41 is on the DVD |
| libmeegotouchcore.so.0 | 340 | 0.25.10 (had it) | 0.25.10-1 | git |
| libmeegotouchviews.so.0 | 34 | same package | 0.25.10-1 | git |
| libmeegotouchextensions.so.0 | 4 | same package | 0.25.10-1 | git |
| libmeegotouchsettings.so.0 | 0 | same package | 0.25.10-1 | git |
| libQtCore, Gui, DBus, Sql .so.4 | 243, 246, 19, 31 | 4.8.7 (had it) | 4.7.4 | Debian |
| libdbus-1, libX11 | 0, 3 | Debian forky | 1.4.6, 1.4.3 | Debian |
| libstdc++, libgcc_s, libc, libm, libpthread, librt | 15, 4, 9, 0, 0, 0 | Debian forky | Harmattan | Debian |

The last row counts as six, Qt as four: 25 in all. With current glibc librt is empty and the
linker drops libpthread and librt from NEEDED.

- The library directory of system-ui is the same, file by file, in the DVD's 1.2.24-2 and in the
  Gitorious tag 1.3.2-1 (git blob hashes compared).
- qmlog 0.10, iodata 0.18 and the sensord 0.6.44 (device: 0.6.46.1) client library are new packages too, as
  dependencies of timed and qmsystem2.

## Left out or different

- qmsystem2: battery calls use Nokia's own stub (no bme IPC library), and system information is
  off (no libsysinfo). The app uses neither. It is built against Sailfish's mce, dsme, iphb and
  usb-moded headers.
- duicontrolpanel: only the library, built with its MEEGO switch, which drops libsysinfo. The
  switch also swaps the two applet directories; the app only uses the D-Bus proxy.
- timed: only the client libraries, built with the MEEGO switch. The daemon needs libcreds and
  aegis. The app calls nothing in libtimed.
- `std::string` in exported C++ names has the new ABI (`std::__cxx11`). Only libtimed, libqmlog
  and libiodata export such names, and the app uses none.
- libmeegotouchhome is built with BENCHMARKS=on, as Nokia did.

The soname of our first libmeegotouchhome package (1.2.2, branch meego-arm64) is wrong:
`libmeegotouchhome.so.meegotouchhome`. `configure` cuts the version out of the changelog and needs
an upstream revision (`1.2.2-1`). Fixed here for 1.3.2; the other branch still has it.

## Library without source

Only maemo-meegotouch-interfaces. The app uses one class of it, in `SwipeEventsView`:

    CalendarInterface(const QString &preferredService, QObject *parent)
    void open(const QStringList &)

It is a thin D-Bus proxy that Nokia generated with `m-servicefwgen` from
`com.nokia.maemo.meegotouch.CalendarInterface.xml`. We do the same: the package has that XML,
written from the methods in the SDK header, and builds the same class with the same soname. The
generated headers declare the same methods as the SDK ones. This is the whole replacement; the
other ten interfaces of the package can be made the same way if something needs them.

## 64-bit check of the app

No compile errors, so no trial patches. What was read by hand or found with
`-Wextra -Wfloat-conversion -Wdouble-promotion`:

| Place | Finding | Fix |
|---|---|---|
| include/compat/thumbnailer.h | Private member and two parameter names are guesses | Use the header of our libthumbnailer-dev; the defaults were guessed right, the names are autoCancel and sendRemainingSignals |
| swipedesktopview.cpp, setViewProperty | Format 32 property from a `long` | Correct on LP64 |
| swipedesktopview.cpp, handleXEvent | Reads `data.l[0]` into a `QMap<long, uint>` | Correct, Xlib sign-extends |
| swipeswitcherbuttonview.cpp, queryWindowHasStatusBar | Looks only at the type | Correct |
| swipeeventfeedarea.cpp, hasFreeSpace | On 32 bits the product wraps above 4 GB free | Correct on arm64, behaves better than the original |
| 22 places in six files | `qreal` (now double) cut to `int`: pixmap sizes, icon and line positions, shadow and dimming alpha | Can differ from the N9 by one pixel or alpha step; no change needed |
| swipeswitcherbuttonview.cpp, swipeswitcherview.cpp | `1.0f` and `0.5f` mixed with qreal | Exact values, no change |
| imageblur.cpp | Uses `float` explicitly | Should give the same result as on the N9 |

There are no pointer to int casts, `__arm__` guards or raw structs written to disk in the app.

In the libraries: timed streamed `uint64_t` into QDBusArgument, which is `unsigned long` on
arm64 and has no overload (patched to quint64). qmsystem2 puts an int into a GSList pointer and
compares it the same way, which works.

## Not tested

- Real hardware and GL. The run used the software renderer.
- Everything past the first screen: switcher, event feed, folders, notifications, the calendar,
  control panel and thumbnailer calls, D-Bus adaptors, databases.
- mce, dsme, timed and tumbler were not running in the test.
- libqmlog has a function that calls itself forever (`dispatcher_t::message_abortion` without a
  format). It is in Nokia's source and only reached by log_abort() without a message.
- meventfeedtool needs libmeegotouchevents 1.3.3, for which no source was found on the DVD.
- armhf desktop background extensions and applets cannot be loaded.
