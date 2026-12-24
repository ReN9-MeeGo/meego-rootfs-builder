include(common.pri)
TEMPLATE = lib
TARGET = contextsubscriber
VERSION = 0.0.0
S = $$TOP/libcontextsubscriber/src
OBJECTS_DIR = o-subscriber
MOC_DIR = o-subscriber
INCLUDEPATH += $$S
HEADERS = $$files($$S/*.h) $$TOP/common/logging.h $$TOP/common/sconnect.h
# needs QJson and is only installed, never compiled in
HEADERS -= $$S/contextjson.h
SOURCES = $$files($$S/*.cpp) $$TOP/common/logging.cpp
DEFINES += DEFAULT_CONTEXT_SUBSCRIBER_PLUGINS=\\\"$$LIBDIR/contextkit/subscriber-plugins\\\" \
    DEFAULT_CONTEXT_PROVIDERS=\\\"$$DATADIR/providers/\\\" \
    DEFAULT_CONTEXT_CORE_DECLARATIONS=\\\"$$DATADIR/core.context\\\" \
    DEFAULT_CONTEXT_TYPES=\\\"$$DATADIR/types/\\\" \
    DEFAULT_CONTEXT_CORE_TYPES=\\\"$$DATADIR/types/core.types\\\" \
    CONTEXT_LOG_MODULE_NAME=\\\"libcontextsubscriber\\\"
LIBS += -lcdb
target.path = $$LIBDIR
inc.path = /usr/include/contextsubscriber
for(h, $$list(contextproperty contextpropertyinfo contextregistryinfo iproviderplugin contextproviderinfo asyncdbusinterface timedvalue contexttypeinfo contexttyperegistryinfo assoctree duration contextjson)): inc.files += $$S/$${h}.h
core.path = $$DATADIR
core.files = $$TOP/spec/core.context
types.path = $$DATADIR/types
types.files = $$TOP/spec/core.types
INSTALLS += target inc core types
