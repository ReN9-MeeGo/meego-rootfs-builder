# What each page links with and which optional parts it has.
CP := -DPUBLIC_RELEASE -DHAVE_QMSYSTEM -DHAVE_CONTENT_MANAGER -DHAVE_LIBPROFILE -DHAVE_LIBRESOURCEQT -DHAVE_QUILL_FILTER \
      -DHAVE_QTSPARQL -DHAVE_QTSPARQL_LIVE -DHAVE_CONTENT_ACTION -DHAVE_DEVICELOCK -DMC_EXPORT= \
      '-DM_APPLICATION_EXTENSION_DIR="/usr/lib/aarch64-linux-gnu/meegotouch/applicationextensions"' '-DM_LIBRARY_NAME="$(basename $(NAME))"'
HID := -fvisibility=hidden -fvisibility-inlines-hidden
define CPAGE
DEFS_$(1) := $(CP)
INCS_$(1) := -I$(CURDIR)/src/libmeegocontrol
VIS_$(1)  := $(HID)
endef
$(foreach t,about battery display offline reset soundsettings usb wallpaper,$(eval $(call CPAGE,$(t))))
LIBS_about         := -lcontentaction -lQtSystemInfo -lQtNetwork
LIBS_battery       := -lqmsystem2
LIBS_display       := -lqmsystem2
LIBS_offline       := -lqmsystem2
LIBS_reset         := -lqmsystem2
LIBS_usb           := -lqmsystem2
LIBS_soundsettings := -lcontentmanager -lQtSparql -lQtSystemInfo -ltimed -lprofile -lgstreamer-1.0 -lgobject-2.0 -lglib-2.0 -lresourceqt
# libgallerycore is not ported: the page has no picker for gallery images.
LIBS_wallpaper     := -lthumbnailer -lqtsparqltrackerextensions -lQtSparql -lquillimagefilter -lqmsystem2
ROOT_privatemodeapplet := systemui/
DEFS_privatemodeapplet := '-DM_LIBRARY_NAME="libprivatemodeapplet"'
LIBS_privatemodeapplet := -lmeegotouchsettings -lmeegotouchextensions
ROOT_mimsettings    := im/
EXTRA_mimsettings   := mimsettings moc_mimsettings
LIBS_mimsettings    := -lgconf-2 -lgobject-2.0 -lglib-2.0
DEFS_mimsettings    := -DHAVE_MEEGOTOUCH -DMALIIT_FRAMEWORK_USE_INTERNAL_API '-DM_IM_PLUGINS_DIR="/usr/lib/aarch64-linux-gnu/meego-im-plugins"' \
      '-DMALIIT_TEST_PLUGINS_DIR="/usr/lib/meego-im-settings-applet-tests/plugins"' \
      '-DMALIIT_CONFIG_ROOT="/meegotouch/inputmethods/"' '-DM_LIBRARY_NAME="libmimsettingsapplet"'
