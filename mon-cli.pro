QT       += core network
QT       -= gui
CONFIG   += c++17 console
CONFIG   -= app_bundle

TARGET    = mon-cli
TEMPLATE  = app

SOURCES += \
    src/cli/main_cli.cpp \
    src/cli/loggerengine.cpp \
    src/sensormanager.cpp \
    src/remotecollector.cpp \
    src/remotesyncmanager.cpp

HEADERS += \
    src/cli/loggerengine.h \
    src/sensormanager.h \
    src/remotecollector.h \
    src/remotesyncmanager.h

INCLUDEPATH += src

QMAKE_CXXFLAGS += -std=c++17 -O2

LIBS += -lsensors

isEmpty(PREFIX) {
    PREFIX = /usr/local
}

bin.path = $$PREFIX/bin
bin.files = $$TARGET
INSTALLS += bin
