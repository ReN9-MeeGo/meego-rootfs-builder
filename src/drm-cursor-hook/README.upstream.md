# DRM Cursor Hook - Workaround for Mediatek DRM Kernel Panic

## Problem

The `xorg-video-modesetting` driver triggers a kernel panic in the Mediatek DRM driver when attempting to disable the hardware cursor. The panic occurs in `mtk_atomic_complete()` with a NULL pointer dereference at offset `0x1558`.

**Kernel panic details:**
```
[65920.841646] Unable to handle kernel paging request at virtual address 0000000000001558
[65920.874237] pc : [0xffffffe56dc99ebc] mtk_atomic_complete+0x1424/0x1f00 [mediatek_drm]
[65920.875338] drm_mode_cursor_ioctl+0x44/0x70
```

**Root cause:** `DRM_IOCTL_MODE_CURSOR` with `flags=DRM_MODE_CURSOR_BO` and `handle=0` causes the driver to dereference a NULL pointer when attempting to disable the cursor plane.

## Solution

This repository provides an `LD_PRELOAD` library that intercepts `ioctl()` calls to `/dev/dri/card*` devices and blocks problematic cursor operations before they reach the kernel.

### What it does

- Intercepts `DRM_IOCTL_MODE_CURSOR` and `DRM_IOCTL_MODE_CURSOR2` ioctls
- Detects cursor operations with `handle=0` (no cursor buffer set)
- Returns success to the application without calling the kernel
- Prevents kernel panic while maintaining application functionality

**Note:** The hook blocks **all** cursor operations when `handle=0`, including both cursor disable and cursor move operations, as both can trigger the kernel panic in the mediatek driver.

## Installation

### Method 1: LD_PRELOAD (for testing and client applications)

```bash
# Build the library
gcc -shared -fPIC -O2 -o libdrm_cursor_hook.so drm_cursor_hook.c -ldl

# Test with applications
LD_PRELOAD=./libdrm_cursor_hook.so <application>
```

### Method 2: System-wide installation with patchelf (RECOMMENDED)

This method modifies Xorg to automatically load the hook, preventing kernel panics system-wide.

```bash
# 1. Build the library
gcc -shared -fPIC -O2 -o libdrm_cursor_hook.so drm_cursor_hook.c -ldl

# 2. Install to system library directory
sudo cp libdrm_cursor_hook.so /usr/lib/aarch64-linux-gnu/

# 3. Add as dependency to Xorg
sudo patchelf --add-needed libdrm_cursor_hook.so /usr/lib/xorg/Xorg

# 4. Backup original Xorg (optional but recommended)
sudo cp /usr/lib/xorg/Xorg /usr/lib/xorg/Xorg.backup

# 5. Verify installation
ldd /usr/lib/xorg/Xorg | grep drm_cursor_hook
```

**Note:** This modifies the Xorg binary. You can restore the original with:
```bash
sudo cp /usr/lib/xorg/Xorg.backup /usr/lib/xorg/Xorg
```

## Important Limitations

### LD_PRELOAD does NOT work with Xorg

**Xorg is typically a setuid root binary or has file capabilities.** Linux ignores `LD_PRELOAD` for security reasons when running setuid/setcap binaries.

Check if Xorg is setuid:
```bash
ls -l $(which Xorg)
# If output shows: -rwsr-xr-x (note the 's' bit), it's setuid

getcap $(which Xorg)
# If output shows capabilities, LD_PRELOAD won't work
```

### Workarounds for Xorg

#### Option 1: Disable hardware cursor (RECOMMENDED)

Create `/etc/X11/xorg.conf.d/10-modesetting-swcursor.conf`:

```xorg
Section "Device"
    Identifier  "Mediatek DRM"
    Driver      "modesetting"
    Option      "SWCursor" "true"
    Option      "HWCursor" "false"
EndSection
```

Then restart X:
```bash
sudo systemctl restart display-manager
# or reboot
```

This forces Xorg to use a software cursor, completely avoiding the kernel driver's cursor code path.

#### Option 2: Verify the driver option is working

Check Xorg logs:
```bash
grep -i cursor /var/log/Xorg.0.log
```

You should see lines like:
```
(II) modeset(0): Hardware cursor disabled
(II) modeset(0): Using software cursor
```

#### Option 3: Kernel patch (if you can rebuild the kernel)

The proper fix is to patch the Mediatek DRM driver to handle NULL cursor plane pointers correctly. The bug is in the vendor kernel module.

## Files

- `drm_cursor_hook.c` — LD_PRELOAD library source code
- `test_cursor.c` — Test utility to verify the hook works
- `build.sh` — Build script
- `README.md` — This file

## Technical Details

### Intercepted ioctls

| Ioctl | Request Code | Structure |
|-------|--------------|-----------|
| `DRM_IOCTL_MODE_CURSOR` | `DRM_IOWR(0xA3, ...)` | `struct drm_mode_cursor` |
| `DRM_IOCTL_MODE_CURSOR2` | `DRM_IOWR(0xBB, ...)` | `struct drm_mode_cursor2` |

### Blocked operations

The hook blocks:
- **Any** cursor ioctl operation with `handle=0`

These operations occur when:
- Moving the cursor off-screen
- Hiding the cursor
- Switching virtual terminals
- Moving cursor when no cursor buffer is currently set
- Any cursor operation before a cursor buffer has been set

### Alternative: Block all cursor BO operations

If you still experience issues, uncomment the section in `drm_cursor_hook.c`:

```c
/* Optionally block all cursor BO operations (uncomment to enable) */
if (cursor->flags & DRM_MODE_CURSOR_BO) {
    if (g_verbose) {
        fprintf(stderr, "drm_cursor_hook: BLOCKED cursor BO operation\n");
    }
    return 0;
}
```

This will block **all** cursor buffer object operations, forcing the application to fall back to software rendering for the cursor.

## Debugging

### Enable verbose logging

```bash
export DRM_HOOK_VERBOSE=1
LD_PRELOAD=./libdrm_cursor_hook.so <application>
```

Output example:
```
drm_cursor_hook: initialized (block_cursor=1, verbose=1)
drm_cursor_hook: DRM_IOCTL_MODE_CURSOR on fd=13: flags=0x1, crtc_id=68, handle=0
drm_cursor_hook: BLOCKED cursor disable (handle=0) - would cause kernel panic
```

### Verify the hook is loaded

```bash
LD_PRELOAD=./libdrm_cursor_hook.so ldd ./test_cursor
# Should show libdrm_cursor_hook.so in the list
```

### Check for strace evidence

Run with strace to verify the ioctl is being intercepted:
```bash
strace -e ioctl LD_PRELOAD=./libdrm_cursor_hook.so ./test_cursor 2>&1 | grep -i cursor
```

## Why this happens

1. Xorg modesetting driver calls `drmModeSetCursor()` or `drmModeSetCursor2()`
2. libdrm translates this to `ioctl(fd, DRM_IOCTL_MODE_CURSOR, ...)`
3. Kernel receives the ioctl with `handle=0` (disable cursor)
4. DRM core calls `drm_atomic_helper_disable_plane()`
5. Mediatek DRM driver's `mtk_atomic_complete()` tries to access plane data
6. **BUG:** Driver assumes plane pointer is valid, but it's NULL for cursor disable
7. NULL pointer dereference at offset 0x1558 → kernel panic

## License

Public domain / CC0. Use freely.

## Contributing

If you find issues or improvements:
1. Test with `DRM_HOOK_VERBOSE=1`
2. Capture strace output
3. Document the specific ioctl call pattern that fails
4. Submit a patch

## See Also

- [DRM documentation](https://www.kernel.org/doc/html/latest/gpu/drm-uapi.html)
- [Xorg modesetting driver](https://www.x.org/wiki/ModeSetting/)
- [LD_PRELOAD tricks](https://blog.jessfraz.com/post/ld_preload/)

---

**Remember:** The proper fix is a kernel driver patch. This is a userspace workaround.
