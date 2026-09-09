#!/bin/sh
#
# Force every MeeGo app to portrait on the Q25's square panel.
#
# MDeviceProfile decides portrait vs landscape by comparing the target's width
# and height, which is a tie at 720x720, and MOrientationTracker has no
# contextkit Screen.TopEdge to fall back on, so apps come up rotated 90 degrees.
# libmeegotouch only exposes -fixed-orientation <angle> on the command line --
# there is no env var and no gconf key -- so the angle has to be baked into the
# Exec lines. The home screen is unaffected; it follows the target conf.

set -e

APPS=/usr/share/applications
FLAG="-fixed-orientation 0"

for f in "$APPS"/*.desktop; do
    [ -f "$f" ] || continue
    grep -q "^Exec=.*invoker" "$f" || continue
    grep -q -- "$FLAG" "$f" && continue
    # %U/%u/%F/%f expand to the file arguments; keep the flag ahead of them so a
    # filename never lands between "-fixed-orientation" and its angle.
    sed -i -e "s/^\(Exec=.*\)\( %[UuFf]\)\(.*\)$/\1 $FLAG\2\3/" \
           -e "/^Exec=.*invoker/{/$FLAG/!s/$/ $FLAG/}" "$f"
    echo "I: forced portrait in $(basename "$f")"
done
