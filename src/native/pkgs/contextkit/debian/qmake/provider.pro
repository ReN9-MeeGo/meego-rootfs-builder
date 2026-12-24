include(common.pri)
TEMPLATE = lib
TARGET = contextprovider
VERSION = 0.0.0
S = $$TOP/libcontextprovider/src
OBJECTS_DIR = o-provider
MOC_DIR = o-provider
CONFIG += link_pkgconfig
PKGCONFIG += dbus-1
# configure used to create this link for <context/service.h>
system(ln -sfn . $$S/context)
INCLUDEPATH += $$S
HEADERS = $$files($$S/*.h) $$TOP/common/logging.h $$TOP/common/sconnect.h
SOURCES = $$files($$S/*.cpp) $$TOP/common/logging.cpp
DEFINES += CONTEXT_LOG_MODULE_NAME=\\\"libcontextprovider\\\"
target.path = $$LIBDIR
inc.path = /usr/include/contextprovider
inc.files = $$S/ContextProvider $$S/contextc.h $$S/context_provider.h
ctx.path = /usr/include/contextprovider/context
ctx.files = $$S/service.h $$S/property.h $$S/group.h
conf.path = /etc/dbus-1/system.d
conf.files = $$TOP/libcontextprovider/libcontextprovider0.conf
INSTALLS += target inc ctx conf
