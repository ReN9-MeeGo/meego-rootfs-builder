. /binfmt.sh
export DEBIAN_FRONTEND=noninteractive
mkdir /repo && cp /debs/*.deb /sailfish/mce-dev_*.deb /repo/ && cd /repo && apt-ftparchive packages . > Packages 2>/dev/null
echo "deb [trusted=yes] file:/repo ./" > /etc/apt/sources.list.d/local.list; apt-get update -qq 2>/dev/null
P="gconf2:arm64 libmeegotouch-qt48-dev:arm64 qt4-meego-cross-tools"
[ $MODE = app ] || P="$P mcompositor:arm64"
[ $MODE = home ] && P="$P libmeegotouchhome0-qt48:arm64 meegotouchhome-qt48:arm64"
# Nokia's theme debs are only unpacked: their maintainer scripts expect Harmattan.
apt-get install -y -qq --no-install-recommends $P > /out/apt.log 2>&1 || { tail -20 /out/apt.log; [ $MODE = home ] || exit 1; }
for d in meegotouchtheme meegotouchtheme-nokia meegotouchtheme-nokia-graphics meegotouchtheme-nokia-icons ui-fonts libcontentaction-data; do dpkg-deb -x /dfl/${d}_*.deb /; done
# The open home screen names images that no shipped theme has; missing ones are drawn solid red.
I=/usr/share/themes/base/meegotouch/images; mkdir -p $I
convert -size 854x480 gradient:navy-skyblue $I/meegotouch-wallpaper-landscape.png
convert -size 480x854 gradient:navy-skyblue $I/meegotouch-wallpaper-portrait.png
convert -size 64x64 xc:gray30 $I/meegotouch-quicklaunchbar-background.png
convert -size 48x48 xc:white $I/icon-m-quicklaunchbar-menu-open.png
export PATH=/usr/lib/aarch64-linux-gnu/qt4/bin:$PATH PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig
mkdir /w && cd /w && cp /t/hello.cpp . && printf 'CONFIG += meegotouch\nSOURCES = hello.cpp\n' > hello.pro && qmake && make 2>&1 | grep -E 'error|\*\*\*'
aarch64-linux-gnu-gcc /t/redirected.c -o redirected -lX11 -lXcomposite
mkdir -p /run/dbus; dbus-daemon --system --fork
Xvfb :5 -screen 0 854x480x24 +extension GLX +extension Composite >/dev/null 2>&1 &
export DISPLAY=:5 HOME=/root LANG=C.UTF-8 M_OUTPUT_LEVEL=debug XDG_RUNTIME_DIR=/run/xdg
mkdir -m700 /run/xdg; sleep 1; eval $(dbus-launch --sh-syntax)
export LIBGL_ALWAYS_SOFTWARE=1
gconftool-2 --type string --set /meegotouch/theme/name blanco; gconftool-2 --get /meegotouch/theme/name
mthemedaemon -software > /out/themedaemon.log 2>&1 & TD=$!
sleep 5
shot() { xwd -root -silent | convert xwd:- /out/$1.png; }
case $MODE in
app) ./hello -software > /out/app.log 2>&1 & A=$!; sleep 25; shot app; xprop -root _NET_SUPPORTING_WM_CHECK ;;
comp|home)
    MCOMPOSITOR_NO_UNREDIRECT=1 mcompositor > /out/comp.log 2>&1 & C=$!; sleep 12; kill -0 $C && echo compositor alive; shot comp0
    if [ $MODE = home ]; then meegotouchhome -software > /out/home.log 2>&1 & A=$!; sleep 25; shot home; fi
    ./hello -software > /out/app.log 2>&1 & A2=$!; [ $MODE = home ] || A=$A2; sleep 22; shot app
    xprop -root | grep -E 'NET_(CLIENT|ACTIVE|SUPPORTING)|MEEGO'
    W=$(xprop -root _NET_ACTIVE_WINDOW | grep -o '0x[0-9a-f]*'); [ -n "$W" ] && xprop -id $W | grep -E "WM_NAME|WM_STATE|ORIENT"; [ -n "$W" ] && ./redirected $W
    kill -0 $C && echo compositor still alive || { wait $C; echo "compositor exit $?"; } ;;
esac
kill -0 $TD && echo themedaemon alive; kill -0 $A && echo app alive || { wait $A; echo "app exit $?"; }
for f in /out/*.log; do echo "## $f"; tail -12 $f; done
