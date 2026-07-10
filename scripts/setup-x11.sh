#!/bin/sh
#
# Configure a self-starting X11 session for UI testing under qemu virt +
# virtio-gpu. Boot -> autologin root on tty1 -> startx -> matchbox + xterm.
# This is the X11-only smoke stage; the MeeGo UI gets layered on later.

set -e

echo "I: allow root/anybody to start X on the VT (test rig, not for production)"
install -d /etc/X11
cat > /etc/X11/Xwrapper.config <<'EOF'
allowed_users=anybody
needs_root_rights=yes
EOF

echo "I: autologin root on tty1 (the virtio-gpu console)"
install -d /etc/systemd/system/getty@tty1.service.d
cat > /etc/systemd/system/getty@tty1.service.d/autologin.conf <<'EOF'
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin root --noclear %I $TERM
EOF

echo "I: start X automatically once root logs in on tty1"
cat > /root/.bash_profile <<'EOF'
if [ "$(tty)" = "/dev/tty1" ] && [ -z "$DISPLAY" ]; then
    exec startx -- -keeptty vt1
fi
EOF

echo "I: xinitrc -> MeeGo session (meegotouchhome via meego-session)"
# mcompositor must be the only window manager, so do NOT start matchbox here.
# For a plain-X debug shell instead, run: STARTX_DEBUG=1 startx (see below).
cat > /root/.xinitrc <<'EOF'
#!/bin/sh
xsetroot -solid black
if [ -n "$STARTX_DEBUG" ]; then
    matchbox-window-manager &
    exec xterm -geometry 100x30+20+20 -title "meego-qemu X11 debug" -e /bin/bash
fi
exec meego-session start
EOF
chmod +x /root/.xinitrc

# Prefer the modesetting driver (virtio-gpu KMS); fall back to fbdev. Xorg
# autodetects, but make the intent explicit and quiet the "no devices" case.
echo "I: minimal xorg.conf.d hints"
install -d /etc/X11/xorg.conf.d
cat > /etc/X11/xorg.conf.d/10-virtio.conf <<'EOF'
Section "OutputClass"
    Identifier  "virtio-gpu"
    MatchDriver "virtio_gpu"
    Driver      "modesetting"
EndSection
EOF

echo "I: force-load virtio_gpu (in case udev coldplug doesn't autoload it)"
install -d /etc/modules-load.d
printf 'virtio_gpu\n' > /etc/modules-load.d/virtio-gpu.conf

echo "I: X11/GPU diagnostics -> serial console (ttyAMA0) for headless debugging"
cat > /etc/systemd/system/x11-diag.service <<'EOF'
[Unit]
Description=Dump X11/GPU state to serial for headless debugging
After=multi-user.target
[Service]
Type=oneshot
ExecStart=/bin/sh -c 'sleep 25; { \
  echo "===== X11-DIAG ====="; \
  echo "-- drm/virtio modules --"; grep -iE "virtio_gpu|^drm|drm_" /proc/modules || echo "NONE"; \
  echo "-- /dev/dri --"; ls -l /dev/dri 2>&1; \
  echo "-- /dev/fb* --"; ls -l /dev/fb* 2>&1; \
  echo "-- dmesg drm/virtio --"; dmesg 2>/dev/null | grep -iE "virtio_gpu|\\[drm|virtio.*gpu|bochs" | tail -30; \
  echo "-- gui procs --"; for c in /proc/[0-9]*/comm; do cat "$c" 2>/dev/null; done | grep -iE "xorg|startx|matchbox|xterm|agetty" | sort | uniq -c; \
  echo "-- Xorg.0.log tail --"; tail -45 /var/log/Xorg.0.log 2>/dev/null || echo "no Xorg.0.log"; \
  echo "===== END DIAG ====="; \
} > /dev/ttyAMA0 2>&1'
[Install]
WantedBy=multi-user.target
EOF
ln -sf /etc/systemd/system/x11-diag.service \
    /etc/systemd/system/multi-user.target.wants/x11-diag.service
