. "$here/nokia-data.sh"
nokia_data duicontrolpanel-aboutapplet duicontrolpanel-batteryapplet duicontrolpanel-displayapplet duicontrolpanel-offlineapplet duicontrolpanel-resetapplet duicontrolpanel-soundsettingsapplet duicontrolpanel-usbapplet duicontrolpanel-wallpaperapplet duicontrolpanel-privatemodeapplet meego-im-settings-applet
# The text input and private mode pages come from other repos.
mkdir -p src/units src/im src/systemui
pkg_files meego-im-settings-applet settings-applet match/targets | tar x -C src/im
pkg_files meegotouch-systemui src/privatemodeapplet match/targets/privatemodeapplet.mk | tar x -C src/systemui
pkg_files maliit src/mimsettings.cpp src/mimsettings.h src/mabstractinputmethodsettings.h src/minputmethodplugin.h | tar x -C src/im/settings-applet --strip-components=1
pkg_files maliit common/minputmethodnamespace.h | tar x -C src/im/settings-applet --strip-components=1
# Only the lists of units; the rest of these files is for Nokia's toolchain.
for f in src/match/targets/*.mk src/systemui/match/targets/privatemodeapplet.mk src/im/match/targets/mimsettings.mk; do
    sed '/^include\|^XFLAGS\|^#\|^DCPSRC\|^INCS\|^DEFS\|^ .*-D/d' "$f" > "src/units/$(basename "$f")"
done
