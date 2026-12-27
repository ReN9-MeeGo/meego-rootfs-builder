# The Qt client and the event loop glue in one build.
TEMPLATE = lib
TARGET = resourceqt
VERSION = 1.0.0
QT = core
CONFIG += link_pkgconfig
PKGCONFIG += dbus-1
LIBS += -lresource
P = ../libresourceqt/include/qt4/policy
INCLUDEPATH += ../libresourceqt/include/qt4 ../libresourceqt/src ../libdbus-qeventloop /usr/include/resource /usr/include
HEADERS = $$P/resource.h $$P/resource-set.h $$P/resources.h $$P/audio-resource.h ../libresourceqt/src/resource-engine.h ../libdbus-qeventloop/dbusconnectioneventloop.h
SOURCES = $$files(../libresourceqt/src/*.cpp) ../libdbus-qeventloop/dbusconnectioneventloop.cpp
target.path = /usr/lib/aarch64-linux-gnu
headers.files = $$P/*.h
headers.path = /usr/include/resource/qt4/policy
INSTALLS = target headers
