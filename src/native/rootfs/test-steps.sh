# Views, app launch and swipes on the native home app. Sets FAIL on any miss.
H=$(active)
is() { name $(active) | grep -q "$1"; }
view() { xprop -id $H _MEEGOTOUCH_DESKTOP_VIEW | grep -q "= $1"; }
ck() { local d=$1; shift; wait_for ${N:-6} "$@" && t "ok   $d" || { t "FAIL $d"; FAIL=1; }; }
running() { cat /proc/[0-9]*/cmdline 2>/dev/null | tr '\0' '\n' | grep -qx "/usr/bin/$1"; }
ck "launcher is the first view" view 1
[ $(convert /out/home.png -format %k info:) -gt 1000 ] && t "ok   home is drawn" || { t "FAIL home is blank"; FAIL=1; }
drag 900 1000 100 1000; ck "drag left: switcher" view 0; sleep 1; shot switcher
drag 100 1000 900 1000; ck "drag back: launcher" view 1; sleep 1
drag 100 1000 900 1000; ck "drag right: events" view 2; sleep 1; shot events
drag 900 1000 100 1000; ck "drag back: launcher" view 1; sleep 2
drag 337 475; N=30 ck "tap on the icon starts Clock (armhf)" is clock; sleep 3; shot app
drag 540 1197 540 300; ck "swipe up from the edge: home" is meegotouchhome; sleep 2; shot swiped
in_r /usr/bin/calc -software > /out/app.log 2>&1 &
N=25 ck "Calculator (armhf) opens" is calc; sleep 3
drag 5 700 800 700; ck "swipe from the left edge: home" is meegotouchhome
for p in mcompositor meegotouchhome mthemedaemon sysuid; do ck "$p still runs" running $p; done
[ -z "$FAIL" ] && t "ALL PASSED" || t "SOME FAILED"
