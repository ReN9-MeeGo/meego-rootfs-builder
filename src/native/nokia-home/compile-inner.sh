#!/bin/bash
# inside the cross container: compile every unit of /app for arm64, one log per unit
. /binfmt.sh; export DEBIAN_FRONTEND=noninteractive
mkdir /repo; cp /debs/*.deb /sailfish/{mce-dev,usb-moded-dev}_*.deb /sailfish/lib{dsme,iphb}*_arm64.deb /repo/; (cd /repo; apt-ftparchive packages . > Packages)
echo "deb [trusted=yes] file:/repo ./" > /etc/apt/sources.list.d/local.list
apt-get update -qq 2>/dev/null
P="qt4-meego-cross-tools"; for d in /repo/*-dev_*_arm64.deb; do n=$(basename $d); P+=" ${n%%_*}:arm64"; done
apt-get install -y -qq --no-install-recommends $P mce-dev libxcomposite-dev:arm64 libxdamage-dev:arm64 libxext-dev:arm64 >/tmp/apt.log 2>&1 || { tail -30 /tmp/apt.log; exit 1; }
export PATH=/usr/lib/aarch64-linux-gnu/qt4/bin:$PATH
cd /app; rm -rf out; mkdir -p out/{o,moc,log}
I=/usr/include
export DEFS='-D_REENTRANT -DQT_SHARED -DQT_NO_DEBUG -DQT_DBUS_LIB -DQT_SQL_LIB -DQT_XML_LIB -DQT_OPENGL_LIB -DQT_GUI_LIB -DQT_NETWORK_LIB -DQT_CORE_LIB'
export INC="-I/app/src -I/app/include -I/app/include/compat -I$I/meegotouchhome -I$I/meegotouch -I$I/qt4 $(for m in QtCore QtGui QtDBus QtSql QtXml QtSvg QtOpenGL QtNetwork; do echo -I$I/qt4/$m; done) -I$I/contextsubscriber -I$I/contentaction -I$I/qmsystem2 -I$I/maemo-meegotouch-interfaces -I$I/notificationsystem -I$I/duicontrolpanel -I$I/thumbnailer -I$I/dbus-1.0 -I/usr/lib/aarch64-linux-gnu/dbus-1.0/include"
cc1() { u=$(basename $1 .cpp); (cd src; aarch64-linux-gnu-g++ -std=gnu++98 -O2 -g -fPIC -Wall -Wextra -Wdouble-promotion -Wfloat-conversion -Wno-template-body $DEFS '-DM_APPLICATION_NAME="meegotouchhome"' $INC -c -o /app/out/o/$u.o $1) > out/log/$u.log 2>&1 && echo "ok $u" || echo "FAIL $u"; }
export -f cc1
for h in src/*.h; do b=$(basename $h .h)
  case $b in *style|*model) M=mmoc.pl;; *) M=moc;; esac
  grep -qE "Q_OBJECT|M_STYLE\b|M_MODEL\b|M_STYLE_INTERNAL|M_MODEL_INTERNAL" $h && (cd src; $M $DEFS $b.h -o /app/out/moc/moc_$b.cpp) >> out/moc.log 2>&1
  case $b in *style) (cd src; mgen --style $b.h /app/out/moc/) >> out/moc.log 2>&1;; *model) (cd src; mgen --model $b.h /app/out/moc/) >> out/moc.log 2>&1;; esac
done
ls /app/src/*.cpp /app/out/moc/*.cpp | xargs -P3 -I{} bash -c 'cc1 {}' > out/summary
sort out/summary | grep FAIL; echo "$(grep -c ^ok out/summary) ok, $(grep -c FAIL out/summary) failed"
L=$(sed '/libstdc++/,$d;s/^lib\(.*\)\.so.*/-l\1/' tools/needed.txt | grep -v rt)
aarch64-linux-gnu-g++ -o out/meegotouchhome out/o/*.o -Wl,--no-as-needed $L -lmeegotouchviews -lX11 > out/link.log 2>&1 && echo linked || { echo "link failed"; grep -oE "undefined reference to .*|cannot find.*" out/link.log | sort | uniq -c | sort -rn | head -60; }
