include(common.pri)
TARGET = update-contextkit-providers
OBJECTS_DIR = o-update
S = $$TOP/libcontextsubscriber
INCLUDEPATH += $$S/src
SOURCES = $$S/update-contextkit-providers/update-contextkit-providers.cpp
DEFINES += DEFAULT_CONTEXT_PROVIDERS=\\\"$$DATADIR/providers/\\\" CONTEXT_LOG_MODULE_NAME=\\\"update-contextkit-providers\\\"
LIBS += -L. -lcontextsubscriber
target.path = /usr/bin
INSTALLS += target
