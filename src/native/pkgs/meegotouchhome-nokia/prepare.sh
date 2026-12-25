# The theme files come from Nokia's package.
dpkg-deb -x "$(echo "$HOME"/MeeGo/DFL61*_debs/meegotouchhome-nokia_1.3.3-1+0m8_*.deb)" nokia
mkdir src/data; cp -r nokia/usr/share src/data/
