#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QString>
#include <QPalette>

namespace ThemeManager
{
    QString lightQss();
    QString darkQss();
    QPalette lightPalette();
    QPalette darkPalette();

    bool isSystemDark();
}

#endif
