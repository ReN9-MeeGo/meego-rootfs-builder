# Vendor kernel modules on the Zinwa Q25 (and why the GPU was missing)

Until 2026-09-09 our device flavour loaded only the ~162 modules the boot
ramdisk brings up, and `/dev/mali0` never existed — so the compositor had no
GPU at all and ran on llvmpipe.

## Who loads the vendor modules

`/vendor/bin/init.insmod.sh` does:

```sh
arg="$(cat /vendor/lib/modules/modules.load)"; modprobe -a -d /vendor/lib/modules $arg
```

On the raw vendor partition `/vendor/lib/modules` is a **symlink to
/vendor_dlkm/lib/modules** (188 files). Droidian's `droid-vendor-overlay` masks
it with a **0-byte `modules.load`**, so the Android container loads *nothing* —
deliberately. Linux owns module loading instead, via:

- `/lib/modules/5.10.247-ga71a6d9a5abe/` — 184 `.ko` plus modules.dep/alias (32 MB)
- `/etc/modules-load.d/gki-dlkm.conf` — 161 modules in the vendor's own order,
  read by `systemd-modules-load.service`

Droidian ends up with 330 loaded: 169 from the initramfs plus 161 from the conf,
and the two sets are disjoint. Keep the overlay's `modules.load` empty; do not
"restore" it.

## The two modules that must NOT load

`clk-disable-unused` and `mtk-pm-domain-disable-unused` (lines 137-138) turn off
clocks and power domains nobody claimed. Droidian gets away with it because all
its drivers have probed by then. Under MeeGo a few still defer, so their clocks
look unused and the PLL gets unprepared with its domain down:

```
Internal error: synchronous external abort: 96000010 [#1] PREEMPT SMP
pc : mtk_pll_unprepare+0x74/0x364 [clk_common]      (X0 -> "clk26m")
mrdump: first crash cpu 4, second crash cpu 0
```

Two CPUs crash at ~6.5 s, long before journald flushes, so the boot leaves no
journal at all — the phone just sits there and then resets. Commenting both out
is enough; everything else in the list loads fine.

Also of note: the touchscreen module is line 1 of the same list and loads
harmlessly from Linux userspace, which is precisely what Droidian does. That
makes `meego-tp-preload.service` redundant.

`emi_mpu` loads here without trouble (it comes from the initramfs). UBports
blacklist `emi-mpu-v2` on their Halium12 MTK ports
(`volla-x23/volla-vidofnir`, `overlay/system/etc/modprobe.d/`) — noted in case a
future kernel needs it, but we do not.

## Ordering

`79-no-of-modalias-autoload.rules` blanks `MODALIAS` for `of:` (device-tree)
devices so udev's `kmod load` cannot race the ordered list — the vendor
modules.alias carries 250 such aliases. USB and PCI autoload are untouched.
`lxc@android.service.d/10-after-modules-load.conf` states the container's
dependency on `systemd-modules-load` outright.

## Result

320 modules, no aborts, and the GPU probes properly:

```
__gpufreq_init_segment_id: efuse_id: 0x1, segment_id: 1
__gpufreq_init_opp_table: number of working GPU OPP: 38
probe of 13fbf000.gpufreq returned 1
probe of 13000000.mali returned 1
```

`mtk_gpufreq_mt6789` needs `nvmem-mt635x-efuse` (line 63) for that segment id;
loading only mali_kbase's `modules.dep` chain stops at line 51, leaves the rail
half-initialised, and resets the board ~30 s later with no trace at all.

## Still not wired into the recipe

The module tree and `gki-dlkm.conf` were installed device-side by hand, copied
out of Droidian's rootfs. They are **not** in `meego-rebuild.yaml` yet — 32 MB of
`.ko` wants a fetch step like `scripts/fetch-droidian-debs.sh` rather than
living in git. A rebuilt image will boot but will again have no GPU.

`/dev/mali0` alone does not give the compositor acceleration: GL is still
llvmpipe (`Accelerated: no`). That needs either libhybris armhf against the
32-bit `/vendor/lib/egl/mt6789/libGLES_mali.so`, or a Mesa build with Panfrost
support for the Mali-G57 (MT6789 = Helio G99).
