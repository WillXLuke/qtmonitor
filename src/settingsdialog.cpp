#include "settingsdialog.h"
#include "translationmanager.h"
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QRadioButton>
#include <QButtonGroup>
#include <QSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QComboBox>
#include <QFileDialog>

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setupUi();
}

void SettingsDialog::setupUi()
{
    setWindowTitle(QT_TR("Settings"));
    QVBoxLayout *main = new QVBoxLayout(this);
    QFormLayout *form = new QFormLayout;

    QRadioButton *celsius = new QRadioButton(QT_TR("Celsius"), this);
    QRadioButton *fahrenheit = new QRadioButton(QT_TR("Fahrenheit"), this);
    celsius->setChecked(true);
    m_unitGroup = new QButtonGroup(this);
    m_unitGroup->addButton(celsius, 0);
    m_unitGroup->addButton(fahrenheit, 1);
    QHBoxLayout *unitLayout = new QHBoxLayout;
    unitLayout->addWidget(celsius);
    unitLayout->addWidget(fahrenheit);
    form->addRow(QT_TR("Temp"), unitLayout);

    m_updateSpin = new QSpinBox(this);
    m_updateSpin->setRange(40, 10000);
    m_updateSpin->setSingleStep(10);
    m_updateSpin->setSuffix(QT_TR("MillisecondUnit"));
    m_updateSpin->setValue(40);
    form->addRow(QT_TR("UpdateInterval"), m_updateSpin);

    m_historySpin = new QSpinBox(this);
    m_historySpin->setRange(50, 5000);
    m_historySpin->setSingleStep(50);
    m_historySpin->setSuffix(" " + QT_TR("Points"));
    m_historySpin->setValue(300);
    form->addRow(QT_TR("History"), m_historySpin);
    m_historySpin->hide();

    m_bufferSpin = new QSpinBox(this);
    m_bufferSpin->setRange(8, 512);
    m_bufferSpin->setSingleStep(8);
    m_bufferSpin->setSuffix(QT_TR("MegaByteUnit"));
    m_bufferSpin->setValue(8);
    form->addRow(QT_TR("BufferSize"), m_bufferSpin);

    m_loggingCheck = new QCheckBox(QT_TR("Log"), this);
    form->addRow(m_loggingCheck);

    QHBoxLayout *logLayout = new QHBoxLayout;
    m_logFolderEdit = new QLineEdit(this);
    m_logFolderEdit->setPlaceholderText(QT_TR("Log"));
    logLayout->addWidget(m_logFolderEdit);
    QPushButton *browse = new QPushButton(QT_TR("Browse"), this);
    connect(browse, &QPushButton::clicked, this, &SettingsDialog::onBrowseLogFolder);
    logLayout->addWidget(browse);
    form->addRow(QT_TR("Log"), logLayout);

    m_trayCheck = new QCheckBox(QT_TR("Tray"), this);
    m_trayCheck->setChecked(true);
    form->addRow(m_trayCheck);

    m_startMinimizedCheck = new QCheckBox(QT_TR("StartMinimized"), this);
    form->addRow(m_startMinimizedCheck);

    m_themeCombo = new QComboBox(this);
    m_themeCombo->addItems({QT_TR("Light"), QT_TR("Dark"), QT_TR("FollowSystem")});
    form->addRow(QT_TR("Theme"), m_themeCombo);

    m_languageCombo = new QComboBox(this);
    m_languageCombo->addItems({QT_TR("Auto"), QT_TR("Chinese"), QT_TR("English")});
    form->addRow(QT_TR("Language"), m_languageCombo);

    main->addLayout(form);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(box);
}

bool SettingsDialog::isCelsius() const
{
    return m_unitGroup->checkedId() == 0;
}

int SettingsDialog::updateInterval() const
{
    return m_updateSpin->value();
}

int SettingsDialog::maxHistory() const
{
    return m_historySpin->value();
}

int SettingsDialog::bufferSizeMb() const
{
    return m_bufferSpin->value();
}

bool SettingsDialog::loggingEnabled() const
{
    return m_loggingCheck->isChecked();
}

QString SettingsDialog::logFolder() const
{
    return m_logFolderEdit->text();
}

bool SettingsDialog::trayEnabled() const
{
    return m_trayCheck->isChecked();
}

bool SettingsDialog::startMinimized() const
{
    return m_startMinimizedCheck->isChecked();
}

int SettingsDialog::themeMode() const
{
    return m_themeCombo->currentIndex();
}

TranslationManager::Language SettingsDialog::language() const
{
    return static_cast<TranslationManager::Language>(m_languageCombo->currentIndex());
}

void SettingsDialog::setCelsius(bool celsius)
{
    m_unitGroup->button(celsius ? 0 : 1)->setChecked(true);
}

void SettingsDialog::setUpdateInterval(int ms)
{
    m_updateSpin->setValue(ms);
}

void SettingsDialog::setMaxHistory(int points)
{
    m_historySpin->setValue(points);
}

void SettingsDialog::setBufferSizeMb(int mb)
{
    m_bufferSpin->setValue(mb);
}

void SettingsDialog::setLoggingEnabled(bool enabled)
{
    m_loggingCheck->setChecked(enabled);
}

void SettingsDialog::setLogFolder(const QString &folder)
{
    m_logFolderEdit->setText(folder);
}

void SettingsDialog::setTrayEnabled(bool enabled)
{
    m_trayCheck->setChecked(enabled);
}

void SettingsDialog::setStartMinimized(bool minimized)
{
    m_startMinimizedCheck->setChecked(minimized);
}

void SettingsDialog::setThemeMode(int mode)
{
    m_themeCombo->setCurrentIndex(mode);
}

void SettingsDialog::setLanguage(TranslationManager::Language lang)
{
    // Language combo: 0=Auto, 1=Chinese, 2=English
    m_languageCombo->setCurrentIndex(static_cast<int>(lang));
}

void SettingsDialog::onBrowseLogFolder()
{
    QString dir = QFileDialog::getExistingDirectory(this, QT_TR("Browse"), m_logFolderEdit->text());
    if (!dir.isEmpty())
        m_logFolderEdit->setText(dir);
}
