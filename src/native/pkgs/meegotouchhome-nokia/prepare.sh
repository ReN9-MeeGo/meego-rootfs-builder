# The theme files come from Nokia's package.
dpkg-deb -x "$(echo "${NOKIA_DEBS:-$HOME/MeeGo/DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs}"/meegotouchhome-nokia_1.3.3-1+0m8_*.deb)" nokia
mkdir src/data; cp -r nokia/usr/share src/data/
