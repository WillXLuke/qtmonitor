#include "mainwindow.h"
#include <QApplication>
#include <QFile>
#include <QLocale>
#include <QIcon>
#include <QSurfaceFormat>
#include <QTimer>
#include <iostream>

static QIcon appIcon()
{
    QIcon icon;
    for (const char *p : { ":/icon/appicon_16.png", ":/icon/appicon_24.png",
                           ":/icon/appicon_32.png", ":/icon/appicon_48.png",
                           ":/icon/appicon_64.png", ":/icon/appicon_128.png",
                           ":/icon/appicon_256.png" }) {
        icon.addFile(QString::fromUtf8(p));
    }
    return icon;
}

int main(int argc, char *argv[])
{
    std::cerr << "[main] start" << std::endl;
    // Ask Qt for a desktop OpenGL context with multisampling so the chart's
    // polylines look smoother. If the platform cannot honour this (e.g.
    // headless / no GPU), Qt silently falls back to software rendering at
    // the QSurfaceFormat layer — our chart widget detects that case and
    // disables its own GL pipeline. We deliberately set this BEFORE
    // QApplication is constructed, otherwise Qt picks the default GL
    // profile before we have a chance to influence it.
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setSamples(4);
    fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication a(argc, argv);
    a.setApplicationName("QtMonitor");
    a.setApplicationVersion("0.0.3");
    a.setWindowIcon(appIcon());
    std::cerr << "[main] QApplication created" << std::endl;

    // Respect the system language so the app starts in the right locale.
    // The user can override this in Settings -> Language.
    QLocale::setDefault(QLocale::system());

    QFile f(":/styles.qss");
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        a.setStyleSheet(QString::fromUtf8(f.readAll()));
        f.close();
    }
    std::cerr << "[main] stylesheet set" << std::endl;

    MainWindow w;
    std::cerr << "[main] MainWindow created" << std::endl;
    w.setWindowIcon(appIcon());
    w.show();
    std::cerr << "[main] MainWindow visible after show():" << w.isVisible()
              << " geometry:" << w.geometry().x() << "," << w.geometry().y()
              << " " << w.geometry().width() << "x" << w.geometry().height()
              << " windowState:" << w.windowState() << std::endl;
    QTimer::singleShot(2000, [&w]() {
        std::cerr << "[main] MainWindow after 2s visible:" << w.isVisible()
                  << " geometry:" << w.geometry().x() << "," << w.geometry().y()
                  << " " << w.geometry().width() << "x" << w.geometry().height()
                  << " windowState:" << w.windowState() << std::endl;
    });
    return a.exec();
}
