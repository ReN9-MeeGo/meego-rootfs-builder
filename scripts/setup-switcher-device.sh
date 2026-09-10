#!/bin/sh
#
# Make the task switcher previews square on the Q25's square panel.
#
# meegotouchhome.css sizes the previews in N9 proportions (21.6mm x 36.8mm,
# 250x426px at this panel's 294 ppi) and crops a status bar off the top, so on
# a 720x720 panel each preview is a tall slice out of a square window. The
# values have to be edited in place: libmeegotouch resolves equally specific
# rules to the first match, so an override appended to the sheet never wins.
#
# Overview is 3 columns, detail view 2, both keeping the stock margins:
#   overview: 3*214 + 2*22 + 2*16 = 718 of 720
#   detail:   2*330 +   22 + 2*16 = 714 of 720

set -e

CSS=/usr/share/themes/base/meegotouch/meegotouchhome/style/meegotouchhome.css

[ -f "$CSS" ] || { echo "E: $CSS missing"; exit 1; }

sed -i -e "s/^\(    cropping-top:\) \$HEIGHT_STATUSBAR;/\1 0;/" \
       -e "s/13.8mm 23.5mm/214px 214px/g" -e "s/24.8mm 12.9mm/214px 214px/g" \
       -e "s/21.6mm 36.8mm/330px 330px/g" -e "s/38.5mm 20.0mm/330px 330px/g" \
       "$CSS"

grep -q "330px 330px" "$CSS" || { echo "E: switcher sizes unpatched"; exit 1; }
echo "I: squared the switcher previews in $CSS"
