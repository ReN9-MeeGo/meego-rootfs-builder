# Boot the packed rootfs like meego-ut-run does (uid 1000, meego-session-ut), on Xvfb.
. /s/binfmt-arm.sh
# Unpacked by an ordinary user, as on the phone: that user then owns every file.
mkdir /r; chown 1000:1000 /r
setpriv --reuid 1000 --regid 1000 --clear-groups tar xzf /rootfs.tar.gz -C /r --exclude='./dev/*' 2> /out/tar.log; tail -3 /out/tar.log
mkdir -p /r/proc /r/dev /r/sys /r/tmp/.X11-unix; mount -t proc proc /r/proc; mount --rbind /dev /r/dev; chmod 1777 /r/tmp /r/tmp/.X11-unix
# Same user as the clients, like Xwayland on the phone, or MIT-SHM fails.
mkdir -m 1777 /tmp/.X11-unix
U='setpriv --reuid 1000 --regid 1000 --clear-groups'
$U Xvfb :1 -screen 0 1080x1200x24 +extension Composite +extension XTEST -nolisten tcp > /out/xvfb.log 2>&1 &
sleep 1; mount --bind /tmp/.X11-unix /r/tmp/.X11-unix; export DISPLAY=:1
cat > /tmp/fn <<'E'
T0=${T0:-$SECONDS}; t() { echo "[$((SECONDS-T0))s] $*"; }
shot() { xwd -root -silent | convert xwd:- /out/$1.png; }
in_r() { chroot --userspec=1000:1000 /r env -i HOME=/home/user USER=user LANG=C.UTF-8 TZ=UTC DISPLAY=:1 $(cat /tmp/env 2>/dev/null) PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
active() { xprop -root _NET_ACTIVE_WINDOW 2>/dev/null | grep -o '0x[0-9a-f]*'; }
name() { xprop -id "$1" WM_NAME WM_CLASS 2>/dev/null | tr '\n' ' '; }
wait_for() { local n=$1; shift; for i in $(seq $n); do "$@" && return 0; sleep 1; done; return 1; }
home_up() { W=$(active); [ -n "$W" ] && [ "$W" != 0x0 ] && name $W | grep -q meegotouchhome; }
drag() { python3 -I /s/drag.py "$@"; }
E
. /tmp/fn
in_r /usr/bin/meego-session-ut ${SESSION_ARGS} > /out/session.log 2>&1 &
wait_for ${BOOT:-90} home_up && t "home is active: $(name $W)" || t "home not active after boot wait"
sleep 6; shot home
# Only the same user may read the session's environment.
$U sh -c 'cat /proc/[0-9]*/environ 2>/dev/null' | tr '\0' '\n' | grep -m1 ^DBUS_SESSION_BUS_ADDRESS= > /tmp/env
[ -n "$KEEP" ] && { t "keeping the session"; sleep $KEEP; exit; }
. /s/test-steps.sh
cp /r/tmp/*.log /out/ 2>/dev/null
grep -lE "Segmentation|undefined symbol|cannot open shared" /out/*.log
kill $(jobs -p) 2>/dev/null; :
