#!/bin/sh
#
# Keep Debian desktop entries that are no use on the phone off the MeeGo
# launcher: xterm (pulled in for the qemu X11 debug session; MeeGo has its own
# Terminal) and python3.x (needs a terminal anyway). meegotouchhome honours
# NotShowIn/OnlyShowIn against the desktop name "X-MeeGo".

set -e

APPS=/usr/share/applications

for f in "$APPS"/debian-xterm.desktop "$APPS"/debian-uxterm.desktop \
         "$APPS"/python3*.desktop; do
    [ -f "$f" ] || continue
    grep -q "^NotShowIn=.*X-MeeGo;" "$f" && continue
    if grep -q "^NotShowIn=" "$f"; then
        sed -i "s/^NotShowIn=\(.*\)$/NotShowIn=\1X-MeeGo;/" "$f"
    else
        sed -i "/^\[Desktop Entry\]/a NotShowIn=X-MeeGo;" "$f"
    fi
    echo "I: hid $(basename "$f") from the launcher"
done
