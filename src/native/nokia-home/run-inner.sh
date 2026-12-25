# start the arm64 test build of Nokia's home app under qemu + Xvfb
. /binfmt.sh; export DEBIAN_FRONTEND=noninteractive
mkdir /repo; cp /debs/*.deb /sailfish/mce-dev_*.deb /sailfish/lib{dsme,iphb}*_arm64.deb /repo/; (cd /repo; apt-ftparchive packages . > Packages 2>/dev/null)
echo "deb [trusted=yes] file:/repo ./" > /etc/apt/sources.list.d/local.list; apt-get update -qq 2>/dev/null
apt-get install -y -qq --no-install-recommends {gconf2,mcompositor,libmeegotouch-bin-qt48,libmeegotouchhome0-qt48,libthumbnailer0-qt48,libnotificationsystem1-qt48,libqmsystem2-qt48,libtimed0-qt48,libduicontrolpanel0-qt48,libmaemomeegotouchcalendarinterface1-qt48}:arm64 > /out/apt.log 2>&1 || { tail -20 /out/apt.log; exit 1; }
echo "## ldd -r"; ldd -r /app/meegotouchhome 2>&1 | grep -E "not found|undefined|symbol" | head; echo "ldd done"
for d in meegotouchtheme meegotouchtheme-nokia meegotouchtheme-nokia-graphics meegotouchtheme-nokia-icons ui-fonts libcontentaction-data; do dpkg-deb -x /dfl/${d}_*.deb /; done
mkdir /n; dpkg-deb -x /dfl/meegotouchhome-nokia_*.deb /n; cp -r /n/etc/xdg /etc/ 2>/dev/null; cp -r /n/usr/share/themes /usr/share/
mkdir -p /run/dbus; dbus-daemon --system --fork
Xvfb :5 -screen 0 854x480x24 +extension GLX +extension Composite >/dev/null 2>&1 &
export DISPLAY=:5 HOME=/root LANG=C.UTF-8 M_OUTPUT_LEVEL=debug XDG_RUNTIME_DIR=/run/xdg LIBGL_ALWAYS_SOFTWARE=1
mkdir -m700 /run/xdg; sleep 1; eval $(dbus-launch --sh-syntax)
gconftool-2 --type string --set /meegotouch/theme/name blanco
mthemedaemon -software > /out/themedaemon.log 2>&1 & sleep 5
mcompositor > /out/comp.log 2>&1 & sleep 12
/app/meegotouchhome -software > /out/home.log 2>&1 & A=$!; sleep 35
xwd -root -silent | convert xwd:- /out/home.png
kill -0 $A && echo "home app alive" || { wait $A; echo "home app exit $?"; }
xprop -root | grep -E "NET_(CLIENT|ACTIVE)|MEEGO"; tail -40 /out/home.log
