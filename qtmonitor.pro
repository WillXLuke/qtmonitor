QT       += core gui widgets printsupport network openglwidgets concurrent
CONFIG   += c++17

TARGET    = qtmonitor
TEMPLATE  = app

# Project layout (see README.md):
#   src/        C++ sources and headers
#   resources/  Qt resource bundle (QSS, icon, app icons)
#   icons/      Multi-resolution PNGs + SVG used by the .deb packaging
#   scripts/    Build / packaging helper scripts
#   packaging/  Debian packaging metadata (dpkg-buildpackage layout)
#   dist/       Built .deb / .changes / .buildinfo artifacts (generated)

SOURCES += \
    src/main.cpp \
    src/mainwindow.cpp \
    src/chartwidget.cpp \
    src/sensormanager.cpp \
    src/temperaturemodel.cpp \
    src/exportdialog.cpp \
    src/settingsdialog.cpp \
    src/alarmdialog.cpp \
    src/aboutdialog.cpp \
    src/statistictablewidget.cpp \
    src/thememanager.cpp \
    src/remotesyncmanager.cpp \
    src/remotesyncdialog.cpp \
    src/remotecollector.cpp \
    src/remotecollectdialog.cpp \
    src/translationmanager.cpp \
    src/marqueelabel.cpp

HEADERS += \
    src/mainwindow.h \
    src/chartwidget.h \
    src/sensormanager.h \
    src/temperaturemodel.h \
    src/exportdialog.h \
    src/settingsdialog.h \
    src/alarmdialog.h \
    src/aboutdialog.h \
    src/statistictablewidget.h \
    src/thememanager.h \
    src/remotesyncmanager.h \
    src/remotesyncdialog.h \
    src/remotecollector.h \
    src/remotecollectdialog.h \
    src/translationmanager.h \
    src/marqueelabel.h

RESOURCES += resources/resources.qrc

QMAKE_CXXFLAGS += -std=c++17 -O2

LIBS += -lsensors

# Debian packaging friendly install target
isEmpty(PREFIX) {
    PREFIX = /usr/local
}

bin.path = $$PREFIX/bin
bin.files = $$TARGET
INSTALLS += bin
