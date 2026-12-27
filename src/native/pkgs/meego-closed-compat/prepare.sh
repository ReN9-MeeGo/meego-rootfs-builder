# Nokia's headers come from the SDK, those that our repos wrote from there. None of them is in git.
sdk=${HARMATTAN_SDK:-$HOME/QtSDK/Madde/sysroots/harmattan_sysroot_10.2011.34-1_slim/usr/include}
match=repos/settings-applets
open=repos/controlpanelapplets/match/compat
mkdir -p repos/settings-applets repos/controlpanelapplets
pkg_files settings-applets include connfcdui/include mynokia/include | tar x -C repos/settings-applets
pkg_files controlpanelapplets match/compat | tar x -C repos/controlpanelapplets
inc=src/include/meego-closed
mkdir -p $inc/contactswidgets
cp "$here"/pkgs/meego-closed-compat/{Makefile,*.cpp,*.c,cellular.h} src/
for h in cellular-qt conndui connsettings devicelock TransferUI TUIClient.h TUITransfer.h conic icd \
        aegis_certman.h aegis_common.h aegis_crypto.h aegis_storage.h \
        libicd-network-wlan-dev.h wlancond.h wlancond-dbus.h; do
    cp -r "$sdk/$h" $inc/
done
cp "${TELEPHONY_HEADERS:-$HOME/MeeGo/telephony-headers}"/include/contactswidgets/* $inc/contactswidgets/
cp "$match"/include/compat/{MNGFClient,mngfclient.h,simlock.h,contactpicker.h} $inc/
cp "$match"/connfcdui/include/urindefrecord.h "$match"/mynokia/include/phoneactivation.h $inc/
cp "$open"/{ContentItemsSheet,ContentItemsPage}.h $inc/
# Qt 4.8 has the operator itself. PR1.3 has one more lock state than the SDK (9, used by the reset page);
# the #ifndef is for match/compat/devicelock, which adds it with a macro called Undefined.
python3 -I - $inc/devicelock/devicelock.h <<'E'
import re, sys
s = open(sys.argv[1]).read()
s, n = re.subn(r'\ninline QDBusArgument &operator<<\(QDBusArgument &argument, const QVariantHash &settings\)\n\{.*?\n\}\n',
               lambda m: '\n#if QT_VERSION < 0x040800' + m.group() + '#endif\n', s, flags=re.S)
assert n == 1
s, n = re.subn(r'(\n +CancelChainedPrompt,[^\n]*)',
               r'\1\n#ifndef Undefined\n        PasswordPromptIfEnabled, /*!< PR1.3 */\n#endif', s)
assert n == 1
open(sys.argv[1], 'w').write(s)
E
