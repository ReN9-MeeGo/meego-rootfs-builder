set -eo pipefail
. /s/binfmt-arm.sh
cp /r/etc/resolv.conf /tmp/resolv.conf 2>/dev/null || :
mkdir /r/native; mount --bind /native /r/native
mount -t proc proc /r/proc; mount --bind /dev /r/dev
cat /etc/resolv.conf > /r/etc/resolv.conf
# No services in here.
printf '#!/bin/sh\nexit 101\n' > /r/usr/sbin/policy-rc.d; chmod +x /r/usr/sbin/policy-rc.d
chroot /r sh -c 'apt-get update -qq || :; DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends /native/*.deb' > /out/apt.log 2>&1 || { tail -40 /out/apt.log; exit 1; }
for f in meego-session meego-session-ut; do install -m 755 /top/scripts/$f /r/usr/bin/$f; done
if [ -f /mesa/mesa-arm64-x11.tar.xz ]; then
    find /r/opt/mesa-kbase-csf -mindepth 1 -delete
    for f in /mesa/*.tar.xz; do tar xJf "$f" --no-same-owner -C /r; done
fi
# dfl-fixup.sh left the rewritten libraries readable by root only.
find /r/usr/lib -type f -perm 600 -name '*.so*' -exec chmod 644 {} +
# Sizes in mm, so that widgets and settings follow the ppi of the screen.
python3 -I /top/scripts/theme-px-to-mm.py /r/usr/share/themes
chroot /r dpkg -C
echo "## ldd"; for f in /usr/bin/meegotouchhome /usr/bin/mcompositor /usr/bin/mthemedaemon /usr/lib/aarch64-linux-gnu/mcompositor/libnokiaswipeextension.so; do
    file -b "/r$f" | cut -d, -f1,2; chroot /r ldd "$f" | grep "not found" || echo "ok $f"; done
umount /r/native /r/proc /r/dev; rmdir /r/native; rm /r/usr/sbin/policy-rc.d
if [ -s /tmp/resolv.conf ]; then cat /tmp/resolv.conf > /r/etc/resolv.conf; fi
# The local deb repo is only needed for building; leave it out and turn it off.
sed -i 's|^deb .*meego-packages|# &|' /r/etc/apt/sources.list
tar c --numeric-owner --exclude='./opt/meego-packages/*' --exclude='./var/cache/apt/archives/*.deb' \
    --exclude='./var/lib/apt/lists/*_*' -C /r . | gzip -3 > /out/meego-arm64-home-titan2-elite.tar.gz.part
mv /out/meego-arm64-home-titan2-elite.tar.gz.part /out/meego-arm64-home-titan2-elite.tar.gz
