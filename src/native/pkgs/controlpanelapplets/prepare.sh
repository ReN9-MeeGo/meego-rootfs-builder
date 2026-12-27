. "$here/nokia-data.sh"
nokia_data duicontrolpanel-aboutapplet duicontrolpanel-batteryapplet duicontrolpanel-displayapplet duicontrolpanel-offlineapplet duicontrolpanel-resetapplet duicontrolpanel-soundsettingsapplet duicontrolpanel-usbapplet duicontrolpanel-wallpaperapplet duicontrolpanel-privatemodeapplet meego-im-settings-applet
# The text input and private mode pages come from other repos.
mkdir -p src/units src/im src/systemui
git -C "$HOME/MeeGo/im-settings-applet-pr13" archive HEAD settings-applet match/targets | tar x -C src/im
git -C "$HOME/MeeGo/meegotouch-systemui-pr13" archive pr13-match src/privatemodeapplet match/targets/privatemodeapplet.mk | tar x -C src/systemui
git -C "$HOME/MeeGo/meego-arm64/src/maliit" archive 0.81.4 src/mimsettings.cpp src/mimsettings.h src/mabstractinputmethodsettings.h src/minputmethodplugin.h | tar x -C src/im/settings-applet --strip-components=1
git -C "$HOME/MeeGo/meego-arm64/src/maliit" archive 0.81.4 common/minputmethodnamespace.h | tar x -C src/im/settings-applet --strip-components=1
# Only the lists of units; the rest of these files is for Nokia's toolchain.
for f in src/match/targets/*.mk src/systemui/match/targets/privatemodeapplet.mk src/im/match/targets/mimsettings.mk; do
    sed '/^include\|^XFLAGS\|^#\|^DCPSRC\|^INCS\|^DEFS\|^ .*-D/d' "$f" > "src/units/$(basename "$f")"
done
