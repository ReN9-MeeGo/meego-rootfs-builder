# Qt 4.8.7 for arm64

Cross-builds Debian's last qt4-x11 source (4.8.7+dfsg-20, from
snapshot.debian.org) for arm64 in a forky amd64 container:

    ./build-forky.sh            # configure, make, install
    ./build-forky.sh make       # resume after a fix (shadow build is incremental)

Output goes under `$WORK` (default `~/MeeGo/qt4-arm64`): `build/`, and the
staged tree in `install/` (Debian multiarch layout, prefix /usr).

Differences from Debian's arm64 build:

- GLES2 + EGL instead of desktop GL, so the MeeGo graphics system plugin and
  libQtMeeGoGraphicsSystemHelper are built (as on Harmattan).
- qreal stays double (the arm64 default); everything on arm64 is built from source.
- No WebKit, phonon, multimedia, qt3support, ICU or OpenSSL (forky has OpenSSL 3).
- `-std=gnu++98` for both the host and the target spec: GCC 16 defaults to C++20.
- moc, uic, rcc, qmake and lrelease in `install/.../qt4/bin` are x86-64 host
  tools; the other tools there are arm64.

`patches/` go on top of Debian's series. `test/smoke.cpp` is a QtCore/QtDBus
check that also loads plugins given as arguments; run it under qemu in an arm64
container with `LD_LIBRARY_PATH` pointing at the staged libs.
