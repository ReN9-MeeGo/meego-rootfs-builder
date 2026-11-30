# xorg-input-mtev (Nokia multitouch X driver)

MeeGo needs real multitouch events. libinput binds the touchscreen otherwise and
only emulates a pointer, so taps work but gestures never arrive.

Upstream: <https://github.com/meefik/xorg-input-mtev> at commit
`045eda60dfc381206a0b4c9511e9d99e9d50b805` ("Fixed problems with optimisation",
2015-11-03).

`mtev-display-scale.patch` adds the `DisplayWidth`/`DisplayHeight` options. The
Q25 panel reports 0..2492 on both axes while MeeGo assumes touch coordinates are
already in screen space, so the driver has to rescale them itself. The patch only
ever existed as an uncommitted working-tree diff on the phone's Droidian install;
it is kept here so it survives.

Build for the device (arm64 forky, matching Xorg 21.1.26, ABI 24.4).
`-std=gnu17`: gcc 15 defaults to C23, where `src/common.h`'s `bool` typedef
is an error.

```sh
git clone https://github.com/meefik/xorg-input-mtev
cd xorg-input-mtev && git checkout 045eda60
git apply ../mtev-display-scale.patch
podman run --rm --arch arm64 -v "$PWD:/w" -w /w debian:forky sh -c '
  apt-get update -qq &&
  apt-get install -y -qq build-essential xserver-xorg-dev libmtdev-dev pkg-config &&
  make OPTS="-g -Wall -fpic -O2 -std=gnu17" &&
  strip --strip-unneeded obj/mtev.so'
```

Then `obj/mtev.so` goes to
`device-overlay/mediatek-drm/usr/lib/xorg/modules/input/mtev_drv.so`, driven by
`20-mtev.conf` in the same overlay.
