#!/bin/sh
# On the phone: install-rebuilt.sh DEBDIR [go]. Without "go" it only simulates.
# Originals: old files in /root/nokia-files.tar.gz, Nokia's debs in /opt/meego-packages.
cd "$1" || exit 1
export DEBIAN_FRONTEND=noninteractive
O="-y --no-install-recommends --allow-downgrades -o Dpkg::Options::=--force-confold"
apt-get -s install $O ./*.deb > /tmp/sim.log 2>&1 || { tail -40 /tmp/sim.log; exit 1; }
echo "install: $(grep -c ^Inst /tmp/sim.log), remove: $(grep ^Remv /tmp/sim.log | tr '\n' ' ')"
[ "$2" = go ] || exit 0
grep -q ^Remv /tmp/sim.log && { echo "refusing to remove packages"; exit 1; }
[ -e /root/nokia-files.tar.gz ] || for d in *.deb; do dpkg-deb -c "$d" | awk '/^-/ {print substr($6, 2)}'; done |
    while read -r f; do [ -f "$f" ] && echo "$f"; done | tar czf /root/nokia-files.tar.gz -T - 2>/dev/null
apt-get install $O ./*.deb > /root/install-rebuilt.log 2>&1; r=$?; sync
tail -5 /root/install-rebuilt.log; dpkg -C; dpkg -l | grep -c '+rebuilt1'; exit $r
