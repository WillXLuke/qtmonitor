#include "thememanager.h"
#include <QGuiApplication>
#include <QProcessEnvironment>

QString ThemeManager::lightQss()
{
    return QStringLiteral(
        "QMainWindow { background: #f8fafc; }\n"
        "QGroupBox { font-weight: bold; border: 1px solid #cbd5e1; border-radius: 6px; margin-top: 8px; padding: 8px; background: #ffffff; }\n"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; color: #334155; }\n"
        "QPushButton { background: #2563eb; color: white; border-radius: 4px; padding: 6px 12px; font-weight: 500; }\n"
        "QPushButton:hover { background: #1d4ed8; }\n"
        "QPushButton:pressed { background: #1e40af; }\n"
        "QPushButton:checked { background: #16a34a; }\n"
        "QTableWidget { background: #ffffff; alternate-background-color: #f1f5f9; gridline-color: #e2e8f0; border-radius: 4px; color: #0f172a; }\n"
        "QHeaderView::section { background: #e2e8f0; padding: 4px; font-weight: bold; color: #334155; border: none; }\n"
        "QStatusBar { background: #e2e8f0; }\n"
        "QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox { border: 1px solid #cbd5e1; border-radius: 4px; padding: 4px; background: #ffffff; color: #0f172a; }\n"
        "QLabel { color: #334155; }\n"
        "QSlider::groove:horizontal { height: 6px; background: #cbd5e1; border-radius: 3px; }\n"
        "QSlider::handle:horizontal { width: 14px; background: #2563eb; border-radius: 7px; margin: -4px 0; }\n"
        "QProgressBar { border-radius: 4px; background: #e2e8f0; }\n"
        "QProgressBar::chunk { background: #2563eb; border-radius: 4px; }\n"
        "QMenuBar { background: #f1f5f9; }\n"
        "QMenuBar::item:selected { background: #cbd5e1; }\n"
        "QMenu { background: #ffffff; border: 1px solid #cbd5e1; }\n"
        "QMenu::item:selected { background: #e2e8f0; }\n"
        "QListWidget { background: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; border-radius: 4px; }\n"
    );
}

QString ThemeManager::darkQss()
{
    return QStringLiteral(
        "QMainWindow { background: #0f172a; }\n"
        "QGroupBox { font-weight: bold; border: 1px solid #334155; border-radius: 6px; margin-top: 8px; padding: 8px; background: #1e293b; }\n"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; color: #cbd5e1; }\n"
        "QPushButton { background: #3b82f6; color: #f8fafc; border-radius: 4px; padding: 6px 12px; font-weight: 500; }\n"
        "QPushButton:hover { background: #2563eb; }\n"
        "QPushButton:pressed { background: #1d4ed8; }\n"
        "QPushButton:checked { background: #16a34a; }\n"
        "QTableWidget { background: #1e293b; alternate-background-color: #0f172a; gridline-color: #334155; border-radius: 4px; color: #e2e8f0; }\n"
        "QHeaderView::section { background: #334155; padding: 4px; font-weight: bold; color: #e2e8f0; border: none; }\n"
        "QStatusBar { background: #334155; }\n"
        "QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox { border: 1px solid #334155; border-radius: 4px; padding: 4px; background: #0f172a; color: #e2e8f0; }\n"
        "QLabel { color: #cbd5e1; }\n"
        "QSlider::groove:horizontal { height: 6px; background: #334155; border-radius: 3px; }\n"
        "QSlider::handle:horizontal { width: 14px; background: #3b82f6; border-radius: 7px; margin: -4px 0; }\n"
        "QProgressBar { border-radius: 4px; background: #0f172a; }\n"
        "QProgressBar::chunk { background: #3b82f6; border-radius: 4px; }\n"
        "QMenuBar { background: #1e293b; }\n"
        "QMenuBar::item:selected { background: #334155; }\n"
        "QMenu { background: #1e293b; border: 1px solid #334155; color: #e2e8f0; }\n"
        "QMenu::item:selected { background: #334155; }\n"
        "QListWidget { background: #0f172a; color: #e2e8f0; border: 1px solid #334155; border-radius: 4px; }\n"
    );
}

QPalette ThemeManager::lightPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(248, 250, 252));
    p.setColor(QPalette::WindowText, QColor(15, 23, 42));
    p.setColor(QPalette::Base, QColor(255, 255, 255));
    p.setColor(QPalette::AlternateBase, QColor(241, 245, 249));
    p.setColor(QPalette::ToolTipBase, QColor(255, 255, 220));
    p.setColor(QPalette::ToolTipText, QColor(15, 23, 42));
    p.setColor(QPalette::Text, QColor(15, 23, 42));
    p.setColor(QPalette::Button, QColor(241, 245, 249));
    p.setColor(QPalette::ButtonText, QColor(15, 23, 42));
    p.setColor(QPalette::BrightText, Qt::red);
    p.setColor(QPalette::Link, QColor(37, 99, 235));
    p.setColor(QPalette::Highlight, QColor(37, 99, 235));
    p.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    return p;
}

QPalette ThemeManager::darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(15, 23, 42));
    p.setColor(QPalette::WindowText, QColor(226, 232, 240));
    p.setColor(QPalette::Base, QColor(30, 41, 59));
    p.setColor(QPalette::AlternateBase, QColor(15, 23, 42));
    p.setColor(QPalette::ToolTipBase, QColor(30, 41, 59));
    p.setColor(QPalette::ToolTipText, QColor(226, 232, 240));
    p.setColor(QPalette::Text, QColor(226, 232, 240));
    p.setColor(QPalette::Button, QColor(30, 41, 59));
    p.setColor(QPalette::ButtonText, QColor(226, 232, 240));
    p.setColor(QPalette::BrightText, QColor(255, 100, 100));
    p.setColor(QPalette::Link, QColor(59, 130, 246));
    p.setColor(QPalette::Highlight, QColor(59, 130, 246));
    p.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(100, 116, 139));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(100, 116, 139));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(100, 116, 139));
    return p;
}

bool ThemeManager::isSystemDark()
{
    QProcessEnvironment pe = QProcessEnvironment::systemEnvironment();
    if (pe.contains("GTK_THEME") && pe.value("GTK_THEME").contains("dark"))
        return true;
    if (pe.contains("QT_STYLE_OVERRIDE")) {
        QString style = pe.value("QT_STYLE_OVERRIDE").toLower();
        if (style.contains("dark") || style.contains("breeze-dark") || style.contains("fusion"))
            return true;
    }
    // Check desktop settings portal
    if (pe.contains("XDG_CURRENT_DESKTOP") && pe.value("XDG_CURRENT_DESKTOP").contains("GNOME")) {
        if (pe.contains("GTK_THEME") && pe.value("GTK_THEME").contains("dark"))
            return true;
    }
    // Heuristic based on application palette luminance
    QPalette pal = QGuiApplication::palette();
    QColor window = pal.color(QPalette::Window);
    QColor text = pal.color(QPalette::WindowText);
    double bgLum = 0.2126 * window.redF() + 0.7152 * window.greenF() + 0.0722 * window.blueF();
    double txLum = 0.2126 * text.redF() + 0.7152 * text.greenF() + 0.0722 * text.blueF();
    return bgLum < 0.5 && txLum > 0.5;
}
