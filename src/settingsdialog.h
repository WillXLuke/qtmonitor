#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <QButtonGroup>
#include <QSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QComboBox>
#include "translationmanager.h"

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    bool isCelsius() const;
    int updateInterval() const;
    int maxHistory() const;
    int bufferSizeMb() const;
    bool loggingEnabled() const;
    QString logFolder() const;
    bool trayEnabled() const;
    bool startMinimized() const;
    int themeMode() const; // 0: light, 1: dark, 2: follow system
    TranslationManager::Language language() const;

    void setCelsius(bool celsius);
    void setUpdateInterval(int ms);
    void setMaxHistory(int points);
    void setBufferSizeMb(int mb);
    void setLoggingEnabled(bool enabled);
    void setLogFolder(const QString &folder);
    void setTrayEnabled(bool enabled);
    void setStartMinimized(bool minimized);
    void setThemeMode(int mode);
    void setLanguage(TranslationManager::Language lang);

private:
    void setupUi();
    void onBrowseLogFolder();

    QButtonGroup *m_unitGroup;
    QSpinBox *m_updateSpin;
    QSpinBox *m_historySpin;
    QSpinBox *m_bufferSpin;
    QCheckBox *m_loggingCheck;
    QLineEdit *m_logFolderEdit;
    QCheckBox *m_trayCheck;
    QCheckBox *m_startMinimizedCheck;
    QComboBox *m_themeCombo;
    QComboBox *m_languageCombo;
};

#endif // SETTINGSDIALOG_H
