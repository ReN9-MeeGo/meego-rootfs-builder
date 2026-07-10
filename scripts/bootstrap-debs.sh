#!/bin/bash

dpkg --force-architecture --root="${ROOTDIR}" --unpack glibc/*.deb \
    debian/gcc-10-base_10.2.1-6_armhf.deb \
    debian/libgcc-s1_10.2.1-6_armhf.deb \
    debian/libcrypt1_4.4.18-4_armhf.deb

ln -sf arm-linux-gnueabihf/ld-linux-armhf.so.3 "${ROOTDIR}/lib/ld-linux.so.3"
# This will fail with older dpkg, will run ldconfig manually instead
rm -f ${ROOTDIR}/var/lib/dpkg/info/libc-bin.triggers
chroot "${ROOTDIR}" dpkg --configure --pending --force-confnew
chroot "${ROOTDIR}" ldconfig

# Install dpkg pre-depends
dpkg --force-architecture --force-breaks --root="${ROOTDIR}" --install \
    debian/libbz2-1.0_1.0.8-4_armhf.deb \
    debian/liblzma5_5.2.5-2.1~deb11u1_armhf.deb \
    debian/libpcre2-8-0_10.36-2+deb11u1_armhf.deb \
    debian/libselinux1_3.1-3_armhf.deb \
    debian/zlib1g_1.2.11.dfsg-2+deb11u2_armhf.deb

# Remove tar from conflicts for busybox package
sed -i -e '/^Conflicts:/ s/tar, //g' "${ROOTDIR}/var/lib/dpkg/status"
sed -i -e '/^\/bin\/tar$/d' "${ROOTDIR}/var/lib/dpkg/info/busybox.list"

# Remove aegis-install due to dpkg diversion
dpkg --force-depends --root="${ROOTDIR}" --remove aegis-install

# Install dpkg and deps
dpkg --force-architecture --force-breaks --force-conflicts --root="${ROOTDIR}" --install \
    debian/dpkg_1.20.13_armhf.deb debian/libacl1_2.2.53-10_armhf.deb \
    debian/tar_1.34+dfsg-1+deb11u1_armhf.deb

# Install apt and deps
dpkg --force-architecture --force-breaks --force-depends --root="${ROOTDIR}" --install \
    debian/adduser_3.118+deb11u1_all.deb \
    debian/apt_2.2.4_armhf.deb \
    debian/debian-archive-keyring_2021.1.1+deb11u1_all.deb \
    debian/gcc-10-base_10.2.1-6_armhf.deb \
    debian/gpgv_2.2.27-2+deb11u2_armhf.deb \
    debian/libapt-pkg6.0_2.2.4_armhf.deb \
    debian/libaudit-common_3.0-2_all.deb \
    debian/libaudit1_3.0-2_armhf.deb \
    debian/libcap-ng0_0.7.9-2.2+b1_armhf.deb \
    debian/libcom-err2_1.46.2-2_armhf.deb \
    debian/libcrypt1_4.4.18-4_armhf.deb \
    debian/libdb5.3_5.3.28+dfsg1-0.8_armhf.deb \
    debian/libffi7_3.3-6_armhf.deb \
    debian/libgcc-s1_10.2.1-6_armhf.deb \
    debian/libgcrypt20_1.8.7-6_armhf.deb \
    debian/libgmp10_6.2.1+dfsg-1+deb11u1_armhf.deb \
    debian/libgnutls30_3.7.1-5+deb11u5_armhf.deb \
    debian/libgpg-error0_1.38-2_armhf.deb \
    debian/libgssapi-krb5-2_1.18.3-6+deb11u5_armhf.deb \
    debian/libhogweed6_3.7.3-1_armhf.deb \
    debian/libidn2-0_2.3.0-5_armhf.deb \
    debian/libk5crypto3_1.18.3-6+deb11u5_armhf.deb \
    debian/libkeyutils1_1.6.1-2_armhf.deb \
    debian/libkrb5-3_1.18.3-6+deb11u5_armhf.deb \
    debian/libkrb5support0_1.18.3-6+deb11u5_armhf.deb \
    debian/liblz4-1_1.9.3-2_armhf.deb \
    debian/libnettle8_3.7.3-1_armhf.deb \
    debian/libnsl2_1.3.0-2_armhf.deb \
    debian/libp11-kit0_0.23.22-1_armhf.deb \
    debian/libpam-modules_1.4.0-9+deb11u1_armhf.deb \
    debian/libpam-modules-bin_1.4.0-9+deb11u1_armhf.deb \
    debian/libpam0g_1.4.0-9+deb11u1_armhf.deb \
    debian/libseccomp2_2.5.1-1+deb11u1_armhf.deb \
    debian/libsemanage-common_3.1-1_all.deb \
    debian/libsemanage1_3.1-1+b2_armhf.deb \
    debian/libsepol1_3.1-1_armhf.deb \
    debian/libssl1.1_1.1.1w-0+deb11u1_armhf.deb \
    debian/libstdc++6_10.2.1-6_armhf.deb \
    debian/libsystemd0_247.3-7+deb11u5_armhf.deb \
    debian/libtasn1-6_4.16.0-2+deb11u1_armhf.deb \
    debian/libtirpc-common_1.3.1-1+deb11u1_all.deb \
    debian/libtirpc3_1.3.1-1+deb11u1_armhf.deb \
    debian/libudev1_247.3-7+deb11u5_armhf.deb \
    debian/libunistring2_0.9.10-4_armhf.deb \
    debian/libxxhash0_0.8.0-2_armhf.deb \
    debian/libzstd1_1.4.8+dfsg-2.1_armhf.deb \
    debian/passwd_4.8.1-1_armhf.deb \
    debian/perl-base_5.32.1-4+deb11u3_armhf.deb

# dpkg --force-architecture --force-depends --force-breaks --force-conflicts --root="${ROOTDIR}" --unpack debian/*.deb || true

# rm -f "${ROOTDIR}/var/lib/dpkg/info/apt.triggers" "${ROOTDIR}/var/lib/dpkg/info/libc-bin.triggers"

# chroot "${ROOTDIR}" dpkg --force-depends --force-confnew --no-triggers --configure --pending || true
# dpkg --force-depends --force-confnew --root="${ROOTDIR}" --configure --pending || true
