TEMPLATE = lib
TARGET = nokiaswipeextension
CONFIG += plugin
QT += opengl dbus
DEFINES += SWIPE_GENERIC_INPUT
INCLUDEPATH += src /usr/include/meegotouch/mcompositor /usr/include/contextsubscriber
UNITS = mswipeanimation mquicklaunchbaranimation mdimeffect mdropshadoweffect \
        minputeventtracker mswipeparallelanimation mswipegestureextension
for(u, UNITS) {
    SOURCES += src/$${u}.cpp
    HEADERS += src/$${u}.h
}
LIBS += -lmcompositor -lcontextsubscriber -lGLESv2 -lX11 -lXi -lXtst -lXdamage -lXfixes
target.path = /usr/lib/aarch64-linux-gnu/mcompositor
INSTALLS += target
