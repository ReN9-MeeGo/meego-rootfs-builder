#!/bin/sh
# Titan 2 Elite under UT: stop hwcomposer and lightdm, run the rootfs Xorg on
# card0 as :1 for T s (default 25) and cycle colours. Never xrandr --off: the
# panel cannot be enabled again until reboot. Lomiri needs a reboot after.
R=$HOME/meego
x() { bwrap --bind "$R" / --dev /dev --proc /proc --tmpfs /tmp \
    --bind /tmp/.X11-unix /tmp/.X11-unix --setenv DISPLAY :1 -- "$@"; }
systemctl --user stop meego-xorg-run2 2>/dev/null
sudo pkill -x Xorg
L=/sys/class/leds/lcd-backlight
echo "== backlight before $(cat $L/brightness)"
sudo lxc-attach -n android -- /system/bin/setprop ctl.stop vendor.hwcomposer-3-2
sudo systemctl stop lightdm
echo "== backlight after stop $(cat $L/brightness)"
sudo rm -rf /tmp/mx; mkdir -p /tmp/mx; chmod 777 /tmp/mx
sudo rm -f /tmp/.X11-unix/X1 /tmp/.X1-lock
sudo mkdir -p /tmp/.X11-unix; sudo chmod 1777 /tmp/.X11-unix
(
    i=0; until [ -S /tmp/.X11-unix/X1 ] || [ $i -ge 30 ]; do sleep 1; i=$((i+1)); done
    [ -S /tmp/.X11-unix/X1 ] || exit 0; sleep 2
    echo "== xrandr"
    x xrandr --output DSI-1 --mode 1080x1200 --rate 90; echo "90 rc=$?"; sleep 1
    x xrandr --output DSI-1 --mode 1080x1200 --rate 60; echo "60 rc=$?"
    x xset s off -dpms
    # The panel's 0x51 brightness resets to 0 on every power-up; /proc/mtkfb
    # sets it directly, past the LED/AAL layers that drop sysfs writes.
    echo "backlight:${BL:-1200}" | sudo tee /proc/mtkfb >/dev/null; echo "mtkfb rc=$?"
    for c in red green blue; do
        echo "== $(date +%T) $c"; x xsetroot -solid $c; sleep 8
    done
) &
echo "== Xorg $(date +%T)"
sudo timeout ${T:-25} bwrap --cap-add ALL --bind "$R" / --dev-bind /dev /dev --proc /proc \
    --bind /sys /sys --tmpfs /tmp --bind /run/udev /run/udev \
    --bind /tmp/.X11-unix /tmp/.X11-unix --bind /tmp/mx /var/log/mx \
    --setenv LD_PRELOAD /usr/lib/arm-linux-gnueabihf/libdrm_cursor_hook.so \
    --setenv DRM_HOOK_BLOCK_SETPROP 0 --setenv DRM_HOOK_DIRTY_FLIP "${FLIP:-1}" \
    -- /usr/lib/xorg/Xorg :1 -noreset -novtswitch -sharevts vt0 -nolisten tcp \
    -logfile /var/log/mx/Xorg.log > /tmp/mx/Xorg.err 2>&1
echo "== Xorg exited $(date +%T)"
wait
sudo grep -E "\((EE|WW)\)|Output|Master|modeset|Mode|DSI|failed" /tmp/mx/Xorg.log | grep -v "Module\|module" | head -40
sudo tail -5 /tmp/mx/Xorg.err
