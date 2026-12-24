TEMPLATE = lib
TARGET = contentaction
VERSION = 0.0.0
S = $$PWD/../src
OBJECTS_DIR = .
MOC_DIR = .
CONFIG += meegotouch link_pkgconfig
QT = core gui xml dbus
PKGCONFIG += gio-2.0 gio-unix-2.0
# GLib's headers use names Qt defines as macros
DEFINES += QT_NO_KEYWORDS LCA_BUILD DEFAULT_ACTIONS=\\\"/usr/share/contentaction\\\" \
    DEFAULT_L10N_DIR=\\\"/usr/share/contentaction/l10n\\\"
QMAKE_CXXFLAGS += -fvisibility=hidden
INCLUDEPATH += $$S
HEADERS = $$S/internal.h $$S/contentaction.h $$S/service.h $$S/contentinfo.h
SOURCES = $$S/contentaction.cpp $$S/service.cpp $$S/dbus.cpp $$S/exec.cpp $$S/mime.cpp \
    $$S/tracker.cpp $$S/highlighter.cpp $$S/highlight.cpp $$S/config.cpp $$S/contentinfo.cpp
target.path = /usr/lib/aarch64-linux-gnu
inc.path = /usr/include/contentaction
inc.files = $$S/contentaction.h $$S/contentinfo.h
INSTALLS += target inc
