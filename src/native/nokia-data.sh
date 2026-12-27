# nokia_data PKG...: unpack what is not code from Nokia's PR1.3 packages into src/nokia-data.
NOKIA_DEBS=${NOKIA_DEBS:-$HOME/MeeGo/DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs}
nokia_data() {
    mkdir -p src/nokia-data
    for n; do dpkg-deb -x "$NOKIA_DEBS/$n"_*.deb src/nokia-data; done
    # Code, Aegis manifests and the plugins of the status menu, which are not ported.
    find src/nokia-data -name '*.so*' -delete
    (cd src/nokia-data; for d in usr/bin usr/share/doc usr/share/aegis usr/share/meegotouch/applicationextensions var/lib; do [ ! -d $d ] || find $d -delete; done
     find . -type f -exec sh -c 'head -c4 "$1" | grep -q ELF && rm "$1"' _ {} \; ; find . -type d -empty -delete)
}
