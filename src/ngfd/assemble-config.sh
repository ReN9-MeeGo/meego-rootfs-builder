#!/bin/sh
# Turns the Sailfish ngfd install tree into one for Harmattan clients: the
# N9's event definitions (ngf-settings-rx71) replace Sailfish's, with the
# few keys Sailfish renamed. Usage: assemble-config.sh <stage> <rx71.deb>
set -e
S=$1
D=$S/usr/share/ngfd
X=$(mktemp -d)
dpkg-deb -x "$2" "$X"
rm -f "$D"/events.d/*.ini
cp "$X"/usr/share/ngfd/events.d/*.ini "$D"/events.d/
rm -rf "$X"
# Harmattan tone-generator pattern 79 (RFC 4733 call waiting), volume in dBm0.
sed -i -e 's/^tonegen.pattern *= *79$/tonegen.type = indicator\ntonegen.pattern = wait/' \
       -e 's/^tonegen.volume *=/tonegen.dbm0 =/' "$D"/events.d/ringtone.ini "$D"/events.d/voip_ringtone.ini

# No mce/callstate (nothing serves them here); route only feeds streamrestore.
cat > "$D"/ngfd.ini <<'INI'
[general]
plugins = dbus;transform;resource;profile;streamrestore;tonegen;canberra;gst
plugins-optional = ffmemless;devicelock;route
sink-order = gst

[keytypes]
core.max_timeout = INTEGER
INI
# The N9's system sound levels and stream-restore roles.
sed -i 's/^system.sound.level *=.*/system.sound.level = 0;60;80;100/' "$D"/plugins.d/50-profile.ini
cat >> "$D"/plugins.d/50-streamrestore.ini <<'INI'
role.x-meego-clock-short-level = profile.general.system.sound.level
set.x-meego-silent = 0
INI
# Clients call the front name (patch 0001); let anyone own and call it.
sed -i 's|</policy>|\t<allow own="com.nokia.NonGraphicFeedback1"/>\n\t\t<allow send_destination="com.nokia.NonGraphicFeedback1"/>\n\t</policy>|' \
    "$S"/etc/dbus-1/system.d/ngfd.conf
