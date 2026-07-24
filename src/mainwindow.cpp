#include "mainwindow.h"
#include "exportdialog.h"
#include "settingsdialog.h"
#include "alarmdialog.h"
#include "aboutdialog.h"
#include "thememanager.h"
#include "remotesyncdialog.h"
#include "remotesyncmanager.h"
#include "remotecollectdialog.h"
#include "remotecollector.h"
#include "translationmanager.h"
#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QLineEdit>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QProgressBar>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QTextStream>
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QDateTime>
#include <QStandardPaths>
#include <QDir>
#include <QCloseEvent>
#include <QSettings>
#include <QDesktopServices>
#include <QStatusBar>
#include <QListWidget>
#include <QScrollBar>
#include <QHostInfo>
#include <QDebug>
#include <QPainter>
#include <QInputDialog>
#include <QStyle>
#include <QLocale>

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

static QIcon alarmIcon()
{
    QIcon icon;
    for (const char *path : { ":/icon/appicon_16.png", ":/icon/appicon_24.png",
                              ":/icon/appicon_32.png", ":/icon/appicon_48.png",
                              ":/icon/appicon_64.png", ":/icon/appicon_128.png",
                              ":/icon/appicon_256.png" }) {
        QPixmap pm = QPixmap(QString::fromUtf8(path));
        if (pm.isNull()) continue;
        // Draw a red circular badge in the bottom-right corner.
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        int badge = qMax(8, pm.width() / 4);
        int x = pm.width() - badge;
        int y = pm.height() - badge;
        p.setBrush(QColor(220, 38, 38));
        p.setPen(QPen(QColor(120, 0, 0), qMax(1, badge / 8)));
        p.drawEllipse(x, y, badge, badge);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

static QIcon normalIcon()
{
    return appIcon();
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    m_remoteSync = new RemoteSyncManager(this);
    m_remoteCollector = new RemoteCollector(this);
    connect(m_remoteCollector, &RemoteCollector::readingsReceived,
            this, &MainWindow::onRemoteReadingsReceived);
    connect(m_remoteCollector, &RemoteCollector::statusChanged,
            this, [this](const QString &msg) {
        if (m_remoteStatusLabel)
            m_remoteStatusLabel->setText(QT_TR("RemoteStatus") + ": " + msg);
    });
    loadSettings();
    setupUi();
    setupMenu();
    setupTray();
    applyLanguage();
    applyTheme();
    updateMinimumWidth();

    // Make sure the window icon is set even when the platform only consults QApplication.
    setWindowIcon(appIcon());
    qApp->setWindowIcon(appIcon());

    if (!m_sensorManager.initialize()) {
        QMessageBox::warning(this, QT_TR("SensorInitFail"),
            QT_TR("SensorInitFailText"));
    }

    const QStringList sensors = m_sensorManager.sensorNames();
    if (sensors.isEmpty()) {
        m_sensorCombo->addItem(QT_TR("NoSensor"));
        m_statusLabel->setText(QT_TR("NoSensorDetected"));
    } else {
        for (const QString &name : sensors) {
            m_sensorCombo->addItem(name);
            m_enabledSensors.insert(name);
        }
        m_sensorCombo->setCurrentIndex(-1);
        m_statusLabel->setText(QString("%1: %2").arg(QT_TR("SensorCount")).arg(sensors.size()));
    }
    m_chartWidget->setAllSensorNames(sensors);
    m_chartWidget->setVisibleSensors(sensors);
    populateSensorList();
    m_model.setBufferSizeBytes(qint64(m_bufferSizeMb) * 1024 * 1024);
    m_statisticWidget->setUnit(m_tempUnit == 1.0 ? "°C" : "°F");
    m_statisticWidget->setSensorColors(m_sensorColors);
    m_statisticWidget->refresh();
    syncSensorCheckboxes();

    // Sync the display-range combo with the loaded setting so the chart shows
    // the correct window from the first tick.
    for (int i = 0; i < m_timeWindowCombo->count(); ++i) {
        if (m_timeWindowCombo->itemData(i).toInt() == m_displayRangeSeconds) {
            m_timeWindowCombo->setCurrentIndex(i);
            break;
        }
    }
    m_chartWidget->setTimeWindow(m_displayRangeSeconds);
    m_chartWidget->update();

    m_updateTimer = new QTimer(this);
    connect(m_updateTimer, &QTimer::timeout, this, &MainWindow::onUpdateTimer);

    m_alarmTimer = new QTimer(this);
    m_alarmTimer->setInterval(10000);
    connect(m_alarmTimer, &QTimer::timeout, this, &MainWindow::onAlarmTimeout);

    m_elapsedTimer.start();
    m_updateTimer->start(m_updateIntervalMs);
    m_isMonitoring = true;
    m_startStopBtn->setText(QT_TR("Stop"));
    m_alarmTimer->start();
    m_recordTimeLabel->setText(QT_TR("RecordStart") + ": " + QDateTime::currentDateTime().toString("HH:mm:ss"));

    // Listen for runtime language switches (from Settings dialog or system locale).
    connect(TranslationManager::instance(), &TranslationManager::languageChanged,
            this, &MainWindow::onLanguageChanged);

    onUpdateTimer();
}

MainWindow::~MainWindow() = default;

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void MainWindow::setupUi()
{
    setWindowTitle(QT_TR("AppTitle"));
    setWindowIcon(appIcon());
    qApp->setWindowIcon(appIcon());

    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QHBoxLayout *outerLayout = new QHBoxLayout(central);
    outerLayout->setSpacing(8);
    outerLayout->setContentsMargins(10, 10, 10, 10);

    QVBoxLayout *mainLayout = new QVBoxLayout();
    mainLayout->setSpacing(8);
    outerLayout->addLayout(mainLayout, 1);

    QVBoxLayout *sidebarLayout = new QVBoxLayout();
    sidebarLayout->setSpacing(8);
    outerLayout->addLayout(sidebarLayout, 0);

    QGroupBox *sensorListGroup = new QGroupBox(QT_TR("SensorList"), this);
    m_sensorListGroup = sensorListGroup;
    QVBoxLayout *sensorListLayout = new QVBoxLayout(sensorListGroup);
    m_sensorList = new QListWidget(this);
    m_sensorList->setMinimumWidth(220);
    m_sensorList->setMaximumWidth(340);
    m_sensorList->setSelectionMode(QAbstractItemView::NoSelection);
    m_sensorList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sensorList, &QListWidget::customContextMenuRequested,
            this, &MainWindow::onSensorListContextMenu);
    // The list uses native item delegate rendering; long names are elided
    // automatically by the delegate and the tooltip shows the full name.
    m_sensorList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_sensorList, &QListWidget::itemChanged, this, &MainWindow::onSensorCheckboxChanged);
    sensorListLayout->addWidget(m_sensorList);
    QPushButton *allBtn = new QPushButton(QT_TR("ShowAll"), this);
    QPushButton *noneBtn = new QPushButton(QT_TR("HideAll"), this);
    m_showAllBtn = allBtn;
    m_hideAllBtn = noneBtn;
    connect(allBtn, &QPushButton::clicked, this, &MainWindow::onShowAllClicked);
    connect(noneBtn, &QPushButton::clicked, this, &MainWindow::onHideAllClicked);
    QHBoxLayout *listBtnLayout = new QHBoxLayout();
    listBtnLayout->addWidget(allBtn);
    listBtnLayout->addWidget(noneBtn);
    sensorListLayout->addLayout(listBtnLayout);
    sidebarLayout->addWidget(sensorListGroup, 1);

    QGroupBox *controlGroup = new QGroupBox(QT_TR("Control"), this);
    m_controlGroup = controlGroup;
    QHBoxLayout *ctrlLayout = new QHBoxLayout(controlGroup);
    ctrlLayout->setSpacing(8);
    ctrlLayout->setContentsMargins(8, 8, 8, 8);
    ctrlLayout->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_startStopBtn = new QPushButton(QT_TR("Start"), this);
    connect(m_startStopBtn, &QPushButton::clicked, this, &MainWindow::onToggleMonitoring);
    ctrlLayout->addWidget(m_startStopBtn);

    m_exportBtn = new QPushButton(QT_TR("Export"), this);
    connect(m_exportBtn, &QPushButton::clicked, this, &MainWindow::onExportDialog);
    ctrlLayout->addWidget(m_exportBtn);

    m_settingsBtn = new QPushButton(QT_TR("Settings"), this);
    connect(m_settingsBtn, &QPushButton::clicked, this, &MainWindow::onSettings);
    ctrlLayout->addWidget(m_settingsBtn);

    m_alarmBtn = new QPushButton(QT_TR("Alarms"), this);
    connect(m_alarmBtn, &QPushButton::clicked, this, &MainWindow::onAlarms);
    ctrlLayout->addWidget(m_alarmBtn);

    m_logBtn = new QPushButton(QT_TR("Log"), this);
    m_logBtn->setCheckable(true);
    connect(m_logBtn, &QPushButton::clicked, this, &MainWindow::onToggleLogging);
    ctrlLayout->addWidget(m_logBtn);

    m_startRemoteBtn = new QPushButton(QT_TR("StartRemote"), this);
    connect(m_startRemoteBtn, &QPushButton::clicked, this, &MainWindow::onStartRemote);
    ctrlLayout->addWidget(m_startRemoteBtn);

    m_stopRemoteBtn = new QPushButton(QT_TR("StopRemote"), this);
    connect(m_stopRemoteBtn, &QPushButton::clicked, this, &MainWindow::onStopRemote);
    ctrlLayout->addWidget(m_stopRemoteBtn);

    ctrlLayout->addStretch();

    QWidget *rightCtrl = new QWidget(this);
    QHBoxLayout *rightLayout = new QHBoxLayout(rightCtrl);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(4);
    rightLayout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_selectedSensorLabel = new QLabel(QT_TR("SelectedSensor"), this);
    m_selectedSensorLabel->setVisible(false);

    m_sensorCombo = new QComboBox(this);
    m_sensorCombo->setMinimumWidth(180);
    m_sensorCombo->setMaximumWidth(280);
    m_sensorCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_sensorCombo->setInsertPolicy(QComboBox::NoInsert);
    m_sensorCombo->setVisible(false);
    connect(m_sensorCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onSensorSelectionChanged);

    m_timeWindowLabel = new QLabel(QT_TR("DisplayRange"), this);
    rightLayout->addWidget(m_timeWindowLabel);

    m_timeWindowCombo = new QComboBox(this);
    m_timeWindowCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    struct DisplayRangeItem { const char *key; int seconds; };
    static const DisplayRangeItem items[] = {
        { "Last15Seconds", 15 },
        { "Last30Seconds", 30 },
        { "Last45Seconds", 45 },
        { "Last1Minute", 60 },
        { "Last5Minutes", 300 },
        { "Last10Minutes", 600 },
        { "Last30Minutes", 1800 },
        { "Last1Hour", 3600 },
        { "Last6Hours", 21600 },
        { "Last12Hours", 43200 },
        { "Last24Hours", 86400 },
        { "Last48Hours", 172800 }
    };
    for (const auto &item : items)
        m_timeWindowCombo->addItem(QT_TR(item.key), item.seconds);
    updateTimeWindowComboWidth();
    connect(m_timeWindowCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDisplayRangeChanged);
    rightLayout->addWidget(m_timeWindowCombo);
    rightCtrl->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    ctrlLayout->addWidget(rightCtrl);

    mainLayout->addWidget(controlGroup);

    m_chartWidget = new ChartWidget(this);
    m_chartWidget->setModel(&m_model);
    m_chartWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect(m_chartWidget, &ChartWidget::pointHovered,
            this, [this](const QString &sensor, double time, double value) {
        QString unit = m_tempUnit == 1.0 ? "°C" : "°F";
        m_statusLabel->setText(QString("%1: t=%2s, val=%3%4")
            .arg(sensor).arg(time, 0, 'f', 1).arg(value, 0, 'f', 1).arg(unit));
    });
    connect(m_chartWidget, &ChartWidget::sensorSelected,
            this, &MainWindow::onChartSensorSelected);
    connect(m_chartWidget, &ChartWidget::sensorColorChanged,
            this, &MainWindow::onChartSensorColorChanged);
    mainLayout->addWidget(m_chartWidget, 1);

    m_statisticWidget = new StatisticTableWidget(this);
    m_statisticWidget->setTemperatureModel(&m_model);
    m_statisticWidget->setMaximumHeight(140);
    mainLayout->addWidget(m_statisticWidget);

    QGroupBox *configGroup = new QGroupBox(QT_TR("RealTimeConfig"), this);
    m_configGroup = configGroup;
    QGridLayout *configLayout = new QGridLayout(configGroup);

    m_updateSlider = new QSlider(Qt::Horizontal, this);
    m_updateSlider->setRange(40, 2000);
    // Use the value already loaded from QSettings (or the in-code default of
    // 40 ms) as the slider's initial position. Falling back to the slider's
    // own setValue(100) here would override the saved value on every start.
    m_updateSlider->setValue(m_updateIntervalMs);
    m_updateSlider->setTickInterval(500);
    m_updateSlider->setTickPosition(QSlider::TicksBelow);
    connect(m_updateSlider, &QSlider::valueChanged, this, &MainWindow::onSliderMoved);
    m_updateLabel = new QLabel(QString::number(m_updateIntervalMs) + " ms", this);
    m_updateIntervalLabel = new QLabel(QT_TR("UpdateInterval"), this);
    configLayout->addWidget(m_updateIntervalLabel, 0, 0);
    configLayout->addWidget(m_updateSlider, 0, 1);
    configLayout->addWidget(m_updateLabel, 0, 2);

    configLayout->addItem(new QSpacerItem(1, 1, QSizePolicy::Expanding, QSizePolicy::Minimum), 1, 0, 1, 3);

    mainLayout->addWidget(configGroup);

    m_statusLabel = new QLabel(QT_TR("Ready"), this);
    m_uptimeLabel = new QLabel(QT_TR("Runtime") + ": 00:00:00", this);
    m_alarmStatusLabel = new QLabel(QT_TR("AlarmStatus") + ": " + QT_TR("AlarmNormal"), this);
    m_recordTimeLabel = new QLabel(QT_TR("RecordStart") + ": --", this);
    m_remoteStatusLabel = new QLabel(QT_TR("RemoteSync") + ": " + QT_TR("RemoteStopped"), this);
    m_remoteCollectStatusLabel = new QLabel(QT_TR("RemoteCollect") + ": " + QT_TR("RemoteStopped"), this);

    m_statusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    QStatusBar *bar = statusBar();
    bar->addWidget(m_statusLabel, 1);
    bar->addWidget(m_recordTimeLabel);
    bar->addWidget(m_uptimeLabel);
    bar->addWidget(m_alarmStatusLabel);
    bar->addPermanentWidget(m_remoteCollectStatusLabel);
    bar->addPermanentWidget(m_remoteStatusLabel);

    // Ensure the menu bar and tray are always rebuilt with translated text.
    setupMenu();
    setupTray();

    // Make sure children receive LanguageChange events when the language switches.
    connect(TranslationManager::instance(), &TranslationManager::languageChanged,
            this, &MainWindow::onLanguageChanged);
}

void MainWindow::retranslateUi()
{
    setWindowTitle(QT_TR("AppTitle"));
    setWindowIcon(appIcon());
    qApp->setWindowIcon(appIcon());
    m_startStopBtn->setText(m_isMonitoring ? QT_TR("Stop") : QT_TR("Start"));
    m_exportBtn->setText(QT_TR("Export"));
    m_settingsBtn->setText(QT_TR("Settings"));
    m_alarmBtn->setText(QT_TR("Alarms"));
    m_logBtn->setText(QT_TR("Log"));
    m_startRemoteBtn->setText(QT_TR("StartRemote"));
    m_stopRemoteBtn->setText(QT_TR("StopRemote"));
    m_selectedSensorLabel->setText(QT_TR("SelectedSensor"));
    m_timeWindowLabel->setText(QT_TR("DisplayRange"));
    m_recordTimeLabel->setText(QT_TR("RecordStart") + ": " + (m_isMonitoring ? QDateTime::currentDateTime().toString("HH:mm:ss") : "--"));
    m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + QT_TR("AlarmNormal"));
    m_remoteStatusLabel->setText(QT_TR("RemoteSync") + ": " + (m_remoteSync->isEnabled() ? QT_TR("RemoteSyncStarted") : QT_TR("RemoteSyncStopped")));
    m_remoteCollectStatusLabel->setText(QT_TR("RemoteCollect") + ": " + (m_remoteCollector && m_remoteCollector->isRunning() ? QT_TR("RemoteCollectStarted") : QT_TR("RemoteCollectStopped")));
    // Refresh display-range combo items so language switching updates the labels.
    int currentIndex = m_timeWindowCombo->currentIndex();
    if (currentIndex < 0) currentIndex = 0;
    m_timeWindowCombo->setItemText(0, QT_TR("Last15Seconds"));
    m_timeWindowCombo->setItemText(1, QT_TR("Last30Seconds"));
    m_timeWindowCombo->setItemText(2, QT_TR("Last45Seconds"));
    m_timeWindowCombo->setItemText(3, QT_TR("Last1Minute"));
    m_timeWindowCombo->setItemText(4, QT_TR("Last5Minutes"));
    m_timeWindowCombo->setItemText(5, QT_TR("Last10Minutes"));
    m_timeWindowCombo->setItemText(6, QT_TR("Last30Minutes"));
    m_timeWindowCombo->setItemText(7, QT_TR("Last1Hour"));
    m_timeWindowCombo->setItemText(8, QT_TR("Last6Hours"));
    m_timeWindowCombo->setItemText(9, QT_TR("Last12Hours"));
    m_timeWindowCombo->setItemText(10, QT_TR("Last24Hours"));
    m_timeWindowCombo->setItemText(11, QT_TR("Last48Hours"));
    m_timeWindowCombo->setCurrentIndex(currentIndex);
    // Option labels changed width with the new language — recompute the combo
    // width so the longest one still fits before we size the window.
    updateTimeWindowComboWidth();
    m_statisticWidget->retranslateHeaders();

    // Group-box titles and sidebar buttons that are only created once.
    if (m_sensorListGroup) m_sensorListGroup->setTitle(QT_TR("SensorList"));
    if (m_controlGroup) m_controlGroup->setTitle(QT_TR("Control"));
    if (m_configGroup) m_configGroup->setTitle(QT_TR("RealTimeConfig"));
    if (m_updateIntervalLabel) m_updateIntervalLabel->setText(QT_TR("UpdateInterval"));
    if (m_showAllBtn) m_showAllBtn->setText(QT_TR("ShowAll"));
    if (m_hideAllBtn) m_hideAllBtn->setText(QT_TR("HideAll"));

    // Rebuild the sensor list so group headers pick up the new language.
    populateSensorList();

    updateStatusBar();
    setupMenu();
    setupTray();
    updateMinimumWidth();
    checkAlarms();
}

void MainWindow::onLanguageChanged()
{
    // Persist the effective language so the choice survives restarts and so
    // the settings dialog reflects it.
    m_language = TranslationManager::instance()->effectiveLanguage();
    saveSettings();
    retranslateUi();
}

// Compute the window minimum width from the control bar's actual content
// (buttons + labels + dropdowns + spacing) so the two dropdowns in the
// Control box never overlap regardless of the current language's text width.
void MainWindow::updateMinimumWidth()
{
    if (!m_controlGroup)
        return;
    // Refresh the combo width first so its real (language-dependent) width is
    // what the layout reports below.
    updateTimeWindowComboWidth();
    // Ensure the layout has calculated sizes for current texts.
    m_controlGroup->ensurePolished();
    int ctrlMin = m_controlGroup->layout()->minimumSize().width();
    // Sidebar (sensor list group) + outer margins + inter-layout spacing.
    int sideMin = m_sensorListGroup ? m_sensorListGroup->minimumSizeHint().width() : 220;
    QMargins cm = contentsMargins();
    int spacing = 8;
    // Extra slack on top of the measured content: covers the group-box frame,
    // the combo dropdown-arrow region that layout()->minimumSize() under-
    // reports, and gives the control bar a comfortable right-hand margin so
    // the time-range dropdown never sits flush against the window edge.
    const int slack = 60;
    int needed = ctrlMin + sideMin + cm.left() + cm.right() + spacing + slack;
    setMinimumWidth(qMax(1100, needed));
    setMinimumHeight(760);
}

// The display-range combobox uses a hardcoded width, which truncates the
// option text when the window is shrunk or the language has wider strings
// (e.g. "Last 48 Hours" vs "最近48小时"). Measure the widest option with the
// widget's own font, add room for the dropdown arrow + frame padding, and set
// that as the combo's fixed content width. Called at startup and after every
// retranslation so both English and Chinese fit.
void MainWindow::updateTimeWindowComboWidth()
{
    if (!m_timeWindowCombo)
        return;
    QFontMetrics fm(m_timeWindowCombo->font());
    int maxText = 0;
    for (int i = 0; i < m_timeWindowCombo->count(); ++i)
        maxText = qMax(maxText, fm.horizontalAdvance(m_timeWindowCombo->itemText(i)));
    // Chrome budget for everything around the text: the dropdown arrow button
    // (the little triangle, ~20px incl. its own padding), the combo frame and
    // content margins, the item-view icon/check column, plus slack so the
    // widest option renders with breathing room instead of flush to the edge.
    const int chrome = 72;
    const int w = maxText + chrome;
    m_timeWindowCombo->setMinimumWidth(w);
    m_timeWindowCombo->setMaximumWidth(w);
}

void MainWindow::setupMenu()
{
    QMenuBar *mb = menuBar();
    mb->clear();
    QMenu *fileMenu = mb->addMenu(QT_TR("File"));
    fileMenu->addAction(QT_TR("Export") + " " + QT_TR("Report"), QKeySequence("Ctrl+E"), this, &MainWindow::onExportDialog);
    fileMenu->addSeparator();
    fileMenu->addAction(QT_TR("Exit"), QKeySequence("Ctrl+Q"), qApp, &QApplication::quit);

    QMenu *viewMenu = mb->addMenu(QT_TR("View"));
    viewMenu->addAction(QT_TR("ShowAll"), this, &MainWindow::onShowAllClicked);
    viewMenu->addAction(QT_TR("HideAll"), this, &MainWindow::onHideAllClicked);
    viewMenu->addAction(QT_TR("CurrentView"), this, &MainWindow::onViewCurrent);
    viewMenu->addSeparator();
    viewMenu->addAction(QT_TR("ClearData"), QKeySequence("Ctrl+R"), this, &MainWindow::onClearData);

    QMenu *toolsMenu = mb->addMenu(QT_TR("Tools"));
    toolsMenu->addAction(QT_TR("Settings") + "...", QKeySequence("Ctrl+,"), this, &MainWindow::onSettings);
    toolsMenu->addAction(QT_TR("Alarms") + "...", this, &MainWindow::onAlarms);
    toolsMenu->addAction(QT_TR("Log"), this, &MainWindow::onToggleLogging);
    toolsMenu->addAction(QT_TR("OpenLogFolder"), this, &MainWindow::onOpenLogFolder);
    toolsMenu->addAction(QT_TR("SetTimeWindow") + "...", this, &MainWindow::onSetTimeWindow);
    toolsMenu->addSeparator();
    toolsMenu->addAction(QT_TR("StartRemoteSync"), this, &MainWindow::onStartRemote);
    toolsMenu->addAction(QT_TR("StopRemoteSync"), this, &MainWindow::onStopRemote);
    toolsMenu->addAction(QT_TR("RemoteSync") + "...", this, &MainWindow::onRemoteSync);
    toolsMenu->addSeparator();
    toolsMenu->addAction(QT_TR("StartRemoteCollect"), this, &MainWindow::onStartRemoteCollect);
    toolsMenu->addAction(QT_TR("StopRemoteCollect"), this, &MainWindow::onStopRemoteCollect);
    toolsMenu->addAction(QT_TR("RemoteCollectSettings") + "...", this, &MainWindow::onRemoteCollectSettings);

    QMenu *helpMenu = mb->addMenu(QT_TR("Help"));
    helpMenu->addAction(QT_TR("About") + "...", this, &MainWindow::onAbout);
}

void MainWindow::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    if (!m_trayIcon) {
        m_trayIcon = new QSystemTrayIcon(appIcon(), this);
        m_trayIcon->setToolTip(QT_TR("AppTitle"));
        m_trayMenu = new QMenu(this);
        m_trayMenu->addAction(QT_TR("ShowMainWindow"), this, &QWidget::showNormal);
        m_trayMenu->addAction(QT_TR("Start") + "/" + QT_TR("Stop"), this, &MainWindow::onToggleMonitoring);
        m_trayMenu->addAction(QT_TR("Exit"), qApp, &QApplication::quit);
        m_trayIcon->setContextMenu(m_trayMenu);
        connect(m_trayIcon, &QSystemTrayIcon::activated, this, &MainWindow::onAppIconActivated);
    }
    if (m_trayIcon) {
        // Refresh translated tray menu texts on language switch.
        m_trayIcon->setToolTip(QT_TR("AppTitle"));
        if (m_trayMenu && m_trayMenu->actions().size() >= 3) {
            m_trayMenu->actions()[0]->setText(QT_TR("ShowMainWindow"));
            m_trayMenu->actions()[1]->setText(QT_TR("Start") + "/" + QT_TR("Stop"));
            m_trayMenu->actions()[2]->setText(QT_TR("Exit"));
        }
        // Keep alarm badge consistent after language/theme changes.
        updateTrayIcon();
    }
    m_trayIcon->show();
}

void MainWindow::onUpdateTimer()
{
    if (!m_isMonitoring)
        return;

    double t = m_elapsedTimer.elapsed() / 1000.0;
    QVector<SensorReading> readings = m_sensorManager.readTemperatures();

    for (SensorReading &r : readings) {
        r.value = r.value * m_tempUnit + m_tempOffset;
    }

    m_model.append(readings, t);
    for (const SensorReading &r : readings) {
        m_model.setMeta(r.featureName, r);
    }

    // Trimming the model on every 50 ms tick is wasteful: each call walks
    // every sensor's timestamp vector even when nothing needs to be cut.
    // Once a second is plenty — the display path already windows by tMin.
    if (t - m_lastTrimTime >= 1.0) {
        m_lastTrimTime = t;
        m_model.trimToTimeWindow(m_dataWindowSeconds);
    }

    // Keep deterministic ordering: iterate the canonical local list first,
    // then any enabled remote sensors in stable group order. Using a QSet
    // here would produce a hash-based order that differs from
    // populateSensorList and re-assigns default colors on every tick.
    QStringList visible;
    for (const QString &name : m_sensorManager.sensorNames()) {
        if (m_enabledSensors.contains(name))
            visible << name;
    }
    // Append enabled remote sensors (grouped by host, in stable order) so
    // remote curves show up in the chart too.
    QStringList remoteHosts = m_groupOrder;
    remoteHosts.removeAll(QStringLiteral("__local__"));
    std::sort(remoteHosts.begin(), remoteHosts.end());
    for (const QString &host : remoteHosts) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if (it.value() == host && m_enabledSensors.contains(it.key()))
                visible << it.key();
        }
    }

    m_statisticWidget->setUnit(m_tempUnit == 1.0 ? "°C" : "°F");
    // Ensure every visible sensor has a color in the map so the table Color
    // column shows the curve color even before a user changes it manually.
    for (const QString &name : visible) {
        if (!m_sensorColors.contains(name))
            m_sensorColors.insert(name, m_chartWidget->sensorColorFor(name));
    }
    m_statisticWidget->setSensorColors(m_sensorColors);
    m_statisticWidget->refresh();

    m_chartWidget->setVisibleSensors(visible);
    m_chartWidget->setUnitSuffix(m_tempUnit == 1.0 ? "°C" : "°F");
    m_chartWidget->update();

    qint64 elapsed = m_elapsedTimer.elapsed();
    int total = int(elapsed / 1000.0);
    int h = total / 3600;
    int m = (total / 60) % 60;
    int s = total % 60;
    m_uptimeLabel->setText(QT_TR("Runtime") + ": " + QStringLiteral("%1:%2:%3")
                             .arg(h, 2, 10, QChar('0'))
                             .arg(m, 2, 10, QChar('0'))
                             .arg(s, 2, 10, QChar('0')));

    if (m_loggingEnabled)
        logSnapshot();

    checkAlarms();

    if (m_remoteSync->isEnabled()) {
        m_remoteSync->maybeSend(readings, t, QHostInfo::localHostName(), m_tempUnit == 1.0 ? "°C" : "°F");
    }
}

void MainWindow::onSensorSelectionChanged()
{
    QString name = m_sensorCombo->currentText();
    if (name.isEmpty() || name == QT_TR("NoSensor"))
        return;

    m_chartWidget->setSelectedSensor(name);
}

void MainWindow::onDisplayRangeChanged(int index)
{
    int seconds = m_timeWindowCombo->itemData(index).toInt();
    m_displayRangeSeconds = seconds;
    m_chartWidget->setTimeWindow(seconds);
    m_chartWidget->update();
}

void MainWindow::onSetTimeWindow()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QT_TR("SetTimeWindow"));
    QVBoxLayout *main = new QVBoxLayout(&dlg);
    QHBoxLayout *row = new QHBoxLayout();
    QSpinBox *valueSpin = new QSpinBox(&dlg);
    valueSpin->setRange(1, 99999);
    valueSpin->setValue(qMax(1, m_dataWindowSeconds));
    QComboBox *unitCombo = new QComboBox(&dlg);
    unitCombo->addItem(QT_TR("Seconds"), 1);
    unitCombo->addItem(QT_TR("Minutes"), 60);
    unitCombo->addItem(QT_TR("Hours"), 3600);
    int unitIndex = 0;
    if (m_dataWindowSeconds % 3600 == 0 && m_dataWindowSeconds >= 3600)
        unitIndex = 2;
    else if (m_dataWindowSeconds % 60 == 0 && m_dataWindowSeconds >= 60)
        unitIndex = 1;
    unitCombo->setCurrentIndex(unitIndex);
    if (unitIndex == 2)
        valueSpin->setValue(m_dataWindowSeconds / 3600);
    else if (unitIndex == 1)
        valueSpin->setValue(m_dataWindowSeconds / 60);

    row->addWidget(valueSpin);
    row->addWidget(unitCombo);
    main->addLayout(row);
    main->addWidget(new QLabel(QT_TR("DataWindowHint"), &dlg));

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    main->addWidget(box);

    if (dlg.exec() != QDialog::Accepted)
        return;

    int seconds = valueSpin->value() * unitCombo->currentData().toInt();
    seconds = qBound(15, seconds, 48 * 3600);
    m_dataWindowSeconds = seconds;
    if (m_displayRangeSeconds > m_dataWindowSeconds) {
        m_displayRangeSeconds = m_dataWindowSeconds;
        for (int i = 0; i < m_timeWindowCombo->count(); ++i) {
            if (m_timeWindowCombo->itemData(i).toInt() == m_displayRangeSeconds) {
                m_timeWindowCombo->setCurrentIndex(i);
                break;
            }
        }
        m_chartWidget->setTimeWindow(m_displayRangeSeconds);
    }
    m_model.trimToTimeWindow(m_dataWindowSeconds);
    m_statisticWidget->setTimeWindowSeconds(m_dataWindowSeconds);
    m_statisticWidget->refresh();
    saveSettings();
}

void MainWindow::onToggleMonitoring()
{
    m_isMonitoring = !m_isMonitoring;
    if (m_isMonitoring) {
        m_updateTimer->stop();
        m_updateTimer->start(m_updateIntervalMs);
        m_alarmTimer->stop();
        m_alarmTimer->start();
        m_startStopBtn->setText(QT_TR("Stop"));
        m_chartWidget->setPaused(false);
        m_recordTimeLabel->setText(QT_TR("RecordStart") + ": " + QDateTime::currentDateTime().toString("HH:mm:ss"));
    } else {
        m_updateTimer->stop();
        m_startStopBtn->setText(QT_TR("Start"));
        m_chartWidget->setPaused(true);
        m_recordTimeLabel->setText(QT_TR("RecordStart") + ": --");
        // Flush in-memory data to temporary files so it survives stop/resume and
        // keeps the memory footprint bounded.
        m_model.flushToDisk();
    }
    saveSettings();
}

void MainWindow::onExportDialog()
{
    // Ensure all collected data is on disk before we export, then the model can
    // read it back into the CSV / image without losing any history.
    m_model.flushToDisk();

    ExportDialog dlg(&m_model, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    QString format = dlg.selectedFormat();
    QString path = dlg.selectedPath();
    if (path.isEmpty())
        return;

    if (format == "CSV") {
        // Run the CSV write on a worker thread. Large histories make this a
        // multi-second, blocking loop over every sample; doing it on the GUI
        // thread froze the whole app. The model is internally locked
        // (QReadWriteLock) so a background readRange is safe alongside live
        // collection. The export button is disabled until the write finishes
        // to prevent overlapping exports.
        const QStringList sensors = dlg.selectedSensors();
        const QString unit = m_tempUnit == 1.0 ? "C" : "F";
        m_exportBtn->setEnabled(false);
        m_statusLabel->setText(QT_TR("Export") + "...");

        auto *watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, path]() {
            m_exportBtn->setEnabled(true);
            m_statusLabel->setText(QT_TR("Export") + ": " + path);
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([this, path, sensors, unit]() {
            m_model.exportCsv(path, sensors, unit);
        }));
    } else if (format == "Image") {
        m_chartWidget->exportImage(path, 1600, 900);
        m_statusLabel->setText(QT_TR("Export") + ": " + path);
    }
}

void MainWindow::onSettings()
{
    SettingsDialog dlg(this);
    dlg.setCelsius(m_tempUnit == 1.0);
    dlg.setUpdateInterval(m_updateIntervalMs);
    dlg.setMaxHistory(m_maxHistoryPoints);
    dlg.setBufferSizeMb(m_bufferSizeMb);
    dlg.setLoggingEnabled(m_loggingEnabled);
    dlg.setLogFolder(m_logFolder);
    dlg.setTrayEnabled(m_trayIcon != nullptr);
    dlg.setThemeMode(m_themeMode);
    dlg.setLanguage(m_language);
    if (dlg.exec() != QDialog::Accepted)
        return;

    bool celsius = dlg.isCelsius();
    bool unitChanged = (celsius != (m_tempUnit == 1.0));
    m_tempUnit = celsius ? 1.0 : 1.8;
    m_tempOffset = celsius ? 0.0 : 32.0;
    m_updateIntervalMs = dlg.updateInterval();
    m_updateSlider->setValue(m_updateIntervalMs);
    m_maxHistoryPoints = dlg.maxHistory();
    m_bufferSizeMb = dlg.bufferSizeMb();
    m_model.setBufferSizeBytes(qint64(m_bufferSizeMb) * 1024 * 1024);
    m_chartWidget->setUnitSuffix(celsius ? "°C" : "°F");
    m_statisticWidget->setUnit(celsius ? "°C" : "°F");
    m_themeMode = dlg.themeMode();
    m_language = dlg.language();

    // If the temperature unit changed, the previously collected points are in
    // the OLD unit. Mixing them with new readings (now converted to the new
    // unit) would make the chart jump and show wrong values. Clear the model
    // and restart the elapsed-time base so collection restarts cleanly in
    // the new unit.
    if (unitChanged) {
        m_model.clear();
        m_elapsedTimer.restart();
        m_startRecordTime = QDateTime::currentDateTime();
        m_uptimeLabel->setText(QT_TR("Runtime") + ": 00:00:00");
        m_recordTimeLabel->setText(QT_TR("RecordStart") + ": " + m_startRecordTime.toString("HH:mm:ss"));
        m_statisticWidget->refresh();
        m_chartWidget->update();
        m_statusLabel->setText(QT_TR("UnitChangedCleared"));
    }
    applyLanguage();
    applyTheme();
    // The TranslationManager emits languageChanged() for the whole application;
    // onLanguageChanged() will retranslate all UI and persist the effective language.

    if (dlg.loggingEnabled() != m_loggingEnabled) {
        m_loggingEnabled = dlg.loggingEnabled();
        m_logBtn->setChecked(m_loggingEnabled);
        if (m_loggingEnabled) {
            m_logFolder = dlg.logFolder();
            QDir().mkpath(m_logFolder);
            m_logFilename = m_logFolder + "/qtmonitor_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv";
        }
    }

    if (m_isMonitoring) {
        m_updateTimer->stop();
        m_updateTimer->start(m_updateIntervalMs);
        m_alarmTimer->stop();
        m_alarmTimer->start();
    }
    saveSettings();
}

void MainWindow::onAlarms()
{
    AlarmDialog dlg(m_sensorManager.sensorNames(), this);
    dlg.setThresholds(m_alarmThresholds);
    dlg.setEnabledAlarms(m_alarmsActive.values());
    dlg.setAlarmsEnabled(m_alarmsEnabled);
    dlg.setCelsius(m_tempUnit == 1.0);
    if (dlg.exec() != QDialog::Accepted)
        return;

    QMap<QString, double> thresholds = dlg.thresholds();
    QStringList enabled = dlg.enabledAlarms();
    m_alarmsEnabled = dlg.alarmsEnabled();
    m_alarmsActive = QSet<QString>(enabled.begin(), enabled.end());
    m_alarmThresholds = thresholds;

    if (!m_alarmsEnabled || m_alarmsActive.isEmpty()) {
        m_chartWidget->setAlarmSensors(QStringList());
        m_chartWidget->setAlarmThreshold(0.0);
        m_chartWidget->update();
        return;
    }

    m_chartWidget->setAlarmSensors(enabled);
    // Alarm line shows the minimum active threshold; individual sensors are
    // compared against their own thresholds in checkAlarms.
    double minThreshold = 1e30;
    for (const QString &name : m_alarmsActive) {
        if (m_alarmThresholds.contains(name))
            minThreshold = qMin(minThreshold, m_alarmThresholds.value(name));
    }
    if (minThreshold > 1e29)
        minThreshold = 80.0;
    m_chartWidget->setAlarmThreshold(minThreshold);
    m_chartWidget->update();
    updateAlarmLabels();
}
void MainWindow::onAbout()
{
    AboutDialog dlg(this);
    dlg.exec();
}

void MainWindow::onRemoteSync()
{
    RemoteSyncDialog dlg(m_sensorManager.sensorNames(), this);
    dlg.setManager(m_remoteSync);
    if (dlg.exec() != QDialog::Accepted)
        return;
    saveSettings();
    m_remoteStatusLabel->setText(QT_TR("RemoteStatus") + ": " + (m_remoteSync->isEnabled() ? QT_TR("RemoteStarted") : QT_TR("RemoteStopped")));
}

void MainWindow::onStartRemote()
{
    // Remote sync (client): start pushing local curves to the configured URL.
    m_remoteSync->setEnabled(true);
    m_remoteStatusLabel->setText(QT_TR("RemoteSync") + ": " + QT_TR("RemoteSyncStarted"));
    m_statusLabel->setText(QT_TR("RemoteStatus") + ": " + QT_TR("RemoteSyncStarted"));
    saveSettings();
}

void MainWindow::onStopRemote()
{
    m_remoteSync->setEnabled(false);
    m_remoteStatusLabel->setText(QT_TR("RemoteSync") + ": " + QT_TR("RemoteSyncStopped"));
    m_statusLabel->setText(QT_TR("RemoteStatus") + ": " + QT_TR("RemoteSyncStopped"));
    saveSettings();
}

void MainWindow::onStartRemoteCollect()
{
    if (!m_remoteCollector) return;
    if (!m_remoteCollector->start(8000)) {
        QMessageBox::warning(this, QT_TR("RemoteCollect"),
            QT_TR("RemoteCollectListenFailed") + "\n" + m_remoteCollector->errorString());
        return;
    }
    m_remoteCollectStatusLabel->setText(QT_TR("RemoteCollect") + ": " + QT_TR("RemoteCollectStarted"));
    m_statusLabel->setText(QT_TR("RemoteCollectStarted"));
    saveSettings();
}

void MainWindow::onStopRemoteCollect()
{
    if (m_remoteCollector) {
        m_remoteCollector->stop();
        m_remoteCollectStatusLabel->setText(QT_TR("RemoteCollect") + ": " + QT_TR("RemoteCollectStopped"));
        m_statusLabel->setText(QT_TR("RemoteCollectStopped"));
    }
    saveSettings();
}

void MainWindow::onClearData()
{
    m_model.clear();
    m_model.cleanupSpillFiles();
    m_elapsedTimer.restart();
    m_startRecordTime = QDateTime::currentDateTime();
    m_uptimeLabel->setText(QT_TR("Runtime") + ": 00:00:00");
    m_recordTimeLabel->setText(QT_TR("RecordStart") + ": " + m_startRecordTime.toString("HH:mm:ss"));
    m_statusLabel->setText(QT_TR("DataCleared"));
    m_chartWidget->update();
    m_statisticWidget->refresh();
    saveSettings();
}

void MainWindow::onRemoteCollectSettings()
{
    RemoteCollectDialog dlg(m_remoteCollector, this);
    dlg.exec();
    saveSettings();
}

void MainWindow::onRemoteReadingsReceived(const QString &hostname, const QVector<SensorReading> &readings)
{
    // Fold remote samples into the model. featureName is already
    // "hostname/sensor" from the collector, so each remote host gets its own
    // set of curves and its own group in the Sensor List.
    double t = m_elapsedTimer.elapsed() / 1000.0;
    bool unitIsCelsius = (m_tempUnit == 1.0);
    QVector<SensorReading> converted;
    converted.reserve(readings.size());
    for (SensorReading r : readings) {
        // Convert reported unit -> local display unit. The data is already
        // validated as °C or °F by RemoteCollector::processHttpRequest.
        bool remoteIsCelsius = (r.unit == QStringLiteral("°C"));
        if (remoteIsCelsius) {
            r.value = unitIsCelsius ? r.value : (r.value * 1.8 + 32.0);
        } else {
            // remoteIsFahrenheit
            r.value = unitIsCelsius ? ((r.value - 32.0) / 1.8) : r.value;
        }
        r.unit = unitIsCelsius ? QStringLiteral("°C") : QStringLiteral("°F");
        converted.push_back(r);
    }
    m_model.append(converted, t);

    bool newGroup = false;
    for (const SensorReading &r : converted) {
        m_model.setMeta(r.featureName, r);
        if (!m_sensorGroup.contains(r.featureName)) {
            m_sensorGroup.insert(r.featureName, hostname);
            if (!m_groupOrder.contains(hostname))
                m_groupOrder << hostname;
            // Only auto-enable sensors on their very first appearance. After
            // that the user's explicit checkbox state (including "hidden")
            // is preserved across subsequent POSTs so a single remote push
            // can no longer resurrect a curve the user intentionally hid.
            m_enabledSensors.insert(r.featureName);
            newGroup = true;
        }
        if (!m_sensorColors.contains(r.featureName))
            m_sensorColors.insert(r.featureName, m_chartWidget->sensorColorFor(r.featureName));
    }
    // Rebuild the Sensor List only if the remote topology changed. This keeps
    // checkboxes stable and allows the user to toggle visibility while data
    // keeps streaming in.
    if (newGroup) {
        populateSensorList();
        m_chartWidget->setAllSensorNames(allKnownSensorNames());
    }
}

void MainWindow::onRefreshLocalSensors()
{
    // Re-detect lm-sensors. The set of sensors may have changed because the
    // user plugged/unplugged a probe or a module was loaded/unloaded.
    m_sensorManager.shutdown();
    m_sensorManager.initialize();

    const QStringList currentNames = m_sensorManager.sensorNames();
    const QStringList modelNames = m_model.sensorNames();

    // Remove any local sensor that no longer exists and remove stale remote
    // entries that have no data points.
    for (const QString &name : modelNames) {
        if (!m_sensorGroup.contains(name))
            continue;
        if (m_sensorGroup.value(name) == QStringLiteral("__local__") &&
            !currentNames.contains(name)) {
            m_model.clearSensor(name);
            m_sensorGroup.remove(name);
            m_enabledSensors.remove(name);
            m_sensorColors.remove(name);
        }
    }

    // Ensure any brand-new local sensor is registered and enabled by default.
    for (const QString &name : currentNames) {
        if (!m_sensorGroup.contains(name)) {
            m_sensorGroup.insert(name, QStringLiteral("__local__"));
            m_enabledSensors.insert(name);
            if (!m_sensorColors.contains(name))
                m_sensorColors.insert(name, m_chartWidget->sensorColorFor(name));
        }
    }

    populateSensorList();
    m_chartWidget->setAllSensorNames(allKnownSensorNames());
    m_chartWidget->setVisibleSensors(visibleSensorNames());
    m_chartWidget->update();
    m_statusLabel->setText(QT_TR("SensorsRefreshed") + QStringLiteral(" (%1)").arg(currentNames.size()));
}

void MainWindow::onRefreshRemoteHost(const QString &host)
{
    // Prune sensors under this host that have no data in the model. This is
    // useful when a remote sender stopped sending a particular sensor.
    QStringList toRemove;
    for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
        if (it.value() == host && m_model.pointCount(it.key()) == 0)
            toRemove << it.key();
    }
    for (const QString &name : toRemove) {
        m_sensorGroup.remove(name);
        m_enabledSensors.remove(name);
        m_sensorColors.remove(name);
    }
    if (!toRemove.isEmpty()) {
        populateSensorList();
        m_chartWidget->setAllSensorNames(allKnownSensorNames());
        m_chartWidget->setVisibleSensors(visibleSensorNames());
        m_chartWidget->update();
    }
    m_statusLabel->setText(QT_TR("RemoteHostRefreshed") + QStringLiteral(" %1").arg(host));
}

void MainWindow::onRemoveRemoteHost(const QString &host)
{
    // Remove all sensors belonging to this host from the model and UI state.
    QStringList toRemove;
    for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
        if (it.value() == host)
            toRemove << it.key();
    }
    for (const QString &name : toRemove) {
        m_model.clearSensor(name);
        m_sensorGroup.remove(name);
        m_enabledSensors.remove(name);
        m_sensorColors.remove(name);
    }
    m_groupOrder.removeAll(host);
    populateSensorList();
    m_chartWidget->setAllSensorNames(allKnownSensorNames());
    m_chartWidget->setVisibleSensors(visibleSensorNames());
    m_chartWidget->update();
    m_statusLabel->setText(QT_TR("RemoteHostRemoved") + QStringLiteral(" %1").arg(host));
}

QStringList MainWindow::visibleSensorNames() const
{
    QStringList visible;
    for (const QString &n : m_sensorManager.sensorNames()) {
        if (m_enabledSensors.contains(n))
            visible << n;
    }
    QStringList remoteHosts = m_groupOrder;
    remoteHosts.removeAll(QStringLiteral("__local__"));
    std::sort(remoteHosts.begin(), remoteHosts.end());
    for (const QString &host : remoteHosts) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if (it.value() == host && m_enabledSensors.contains(it.key()))
                visible << it.key();
        }
    }
    return visible;
}

void MainWindow::onToggleTray()
{
    if (m_trayIcon) {
        if (m_trayIcon->isVisible()) {
            m_trayIcon->hide();
        } else {
            m_trayIcon->show();
        }
    }
}

void MainWindow::onAppIconActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        if (isVisible()) {
            hide();
        } else {
            showNormal();
            raise();
            activateWindow();
        }
    }
}

QStringList MainWindow::allKnownSensorNames() const
{
    QStringList out = m_sensorManager.sensorNames();
    QStringList remoteHosts = m_groupOrder;
    remoteHosts.removeAll(QStringLiteral("__local__"));
    std::sort(remoteHosts.begin(), remoteHosts.end());
    for (const QString &host : remoteHosts) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it)
            if (it.value() == host) out << it.key();
    }
    return out;
}

void MainWindow::onShowAllClicked()
{
    const QStringList names = allKnownSensorNames();
    m_enabledSensors = QSet<QString>(names.begin(), names.end());
    m_chartWidget->setVisibleSensors(names);
    syncSensorCheckboxes();
    m_chartWidget->update();
}

void MainWindow::onHideAllClicked()
{
    m_enabledSensors.clear();
    m_chartWidget->setVisibleSensors(QStringList());
    syncSensorCheckboxes();
    m_chartWidget->update();
}

void MainWindow::onShowStatistics()
{
    m_statisticWidget->show();
}

void MainWindow::onToggleLogging()
{
    m_loggingEnabled = m_logBtn->isChecked();
    if (m_loggingEnabled) {
        if (m_logFolder.isEmpty()) {
            m_logFolder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/QtMonitorLogs";
        }
        QDir().mkpath(m_logFolder);
        m_logFilename = m_logFolder + "/qtmonitor_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv";
        m_statusLabel->setText(QT_TR("Log") + ": " + m_logFilename);
    } else {
        m_statusLabel->setText(QT_TR("Log") + " " + QT_TR("Stop"));
    }
    saveSettings();
}

void MainWindow::onOpenLogFolder()
{
    if (m_logFolder.isEmpty()) {
        m_logFolder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/QtMonitorLogs";
    }
    QDir().mkpath(m_logFolder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_logFolder));
}

void MainWindow::onSliderMoved(int value)
{
    m_updateIntervalMs = qBound(40, value, 2000);
    m_updateLabel->setText(QString::number(m_updateIntervalMs) + QT_TR("MillisecondUnit"));
    if (m_isMonitoring) {
        m_updateTimer->stop();
        m_updateTimer->start(m_updateIntervalMs);
        m_alarmTimer->stop();
        m_alarmTimer->start();
    }
    saveSettings();
}

void MainWindow::onAlarmTimeout()
{
    checkAlarms();
}

void MainWindow::onViewCurrent()
{
    QStringList lines;
    const QStringList names = m_sensorManager.sensorNames();
    for (const QString &name : names) {
        double v = m_model.latestValue(name);
        lines << QString("%1: %2%3").arg(name).arg(v, 0, 'f', 1).arg(m_tempUnit == 1.0 ? "°C" : "°F");
    }
    QMessageBox::information(this, QT_TR("Current"), lines.join("\n"));
}

void MainWindow::onSensorCheckboxChanged(QListWidgetItem *item)
{
    if (!item)
        return;
    QString name = item->data(Qt::UserRole).toString();
    if (name.isEmpty()) return;  // group header row
    if (item->checkState() == Qt::Checked) {
        m_enabledSensors.insert(name);
    } else {
        m_enabledSensors.remove(name);
    }
    // Keep ordering consistent with sensorNames() so default colors stay
    // aligned with the sensor list and statistics table. Include both local
    // and remote sensors.
    QStringList visible;
    for (const QString &n : m_sensorManager.sensorNames()) {
        if (m_enabledSensors.contains(n))
            visible << n;
    }
    QStringList remoteHosts = m_groupOrder;
    remoteHosts.removeAll(QStringLiteral("__local__"));
    std::sort(remoteHosts.begin(), remoteHosts.end());
    for (const QString &host : remoteHosts) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if (it.value() == host && m_enabledSensors.contains(it.key()))
                visible << it.key();
        }
    }
    m_chartWidget->setVisibleSensors(visible);
    m_chartWidget->update();
}

void MainWindow::onSensorListContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = m_sensorList->itemAt(pos);
    if (!item)
        return;
    QString name = item->data(Qt::UserRole).toString();
    if (!name.isEmpty())
        return;  // only header rows have context menu

    bool isLocal = item->data(Qt::UserRole + 1).toBool();
    QString host = item->data(Qt::UserRole + 2).toString();

    QMenu menu(this);
    QAction *showAll = menu.addAction(QT_TR("ShowAllGroup"));
    QAction *hideAll = menu.addAction(QT_TR("HideAllGroup"));
    QAction *refresh = menu.addAction(isLocal ? QT_TR("RefreshSensors") : QT_TR("RefreshRemoteHost"));
    QAction *remove = nullptr;
    if (!isLocal)
        remove = menu.addAction(QT_TR("RemoveRemoteHost"));

    QAction *chosen = menu.exec(m_sensorList->mapToGlobal(pos));
    if (chosen == showAll) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if ((isLocal && it.value() == QStringLiteral("__local__")) || it.value() == host)
                m_enabledSensors.insert(it.key());
        }
        syncSensorCheckboxes();
        m_chartWidget->setVisibleSensors(visibleSensorNames());
        m_chartWidget->update();
    } else if (chosen == hideAll) {
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if ((isLocal && it.value() == QStringLiteral("__local__")) || it.value() == host)
                m_enabledSensors.remove(it.key());
        }
        syncSensorCheckboxes();
        m_chartWidget->setVisibleSensors(visibleSensorNames());
        m_chartWidget->update();
    } else if (chosen == refresh) {
        if (isLocal)
            onRefreshLocalSensors();
        else
            onRefreshRemoteHost(host);
    } else if (chosen == remove) {
        onRemoveRemoteHost(host);
    }
}

void MainWindow::onChartSensorSelected(const QString &sensor)
{
    if (!sensor.isEmpty()) {
        m_sensorCombo->setCurrentText(sensor);
    }
}

void MainWindow::onChartSensorColorChanged(const QString &sensor, const QColor &color)
{
    m_sensorColors[sensor] = color;
    m_chartWidget->setSensorColor(sensor, color);
    m_statisticWidget->setSensorColors(m_sensorColors);
    m_chartWidget->update();
    refreshSensorListColors();
}

void MainWindow::onThemeChanged()
{
    applyTheme();
}

void MainWindow::populateSensorList()
{
    // Suppress itemChanged while rebuilding so a slow stream of remote posts
    // does not fight the user who is toggling checkboxes in the sensor list.
    m_sensorList->blockSignals(true);
    m_sensorList->clear();

    // Sensor list grouping: "Local" group for the local SensorManager's
    auto makeHeader = [this](QListWidgetItem *item,
                             const QString &title,
                             bool isLocal,
                             const QString &host = QString()) {
        item->setFlags(Qt::ItemIsEnabled);
        item->setText(title);
        QFont f = item->font();
        f.setBold(true);
        item->setFont(f);
        item->setData(Qt::UserRole, QString());  // empty role = header
        item->setData(Qt::UserRole + 1, isLocal);
        item->setData(Qt::UserRole + 2, host);
        item->setSizeHint(QSize(220, 28));
        m_sensorList->addItem(item);
    };
    auto addHeader = [this, &makeHeader](const QString &title,
                                          bool isLocal, const QString &host = QString()) {
        makeHeader(new QListWidgetItem(), title, isLocal, host);
    };
    auto addSensor = [this](const QString &name) {
        if (!m_sensorColors.contains(name))
            m_sensorColors.insert(name, m_chartWidget->sensorColorFor(name));

        // For remote sensors the stored name is "hostname/sensor" while the
        // human-readable label is just the sensor part. Show the short label
        // in the list; the group header already shows the hostname.
        // For local sensors keep the full chip/feature name (e.g. "coretemp/temp1")
        // so the user can tell which chip a sensor belongs to.
        QString group = m_sensorGroup.value(name, QStringLiteral("__local__"));
        QString displayName = (group == QStringLiteral("__local__")) ? name : m_model.meta(name).label;
        if (displayName.isEmpty())
            displayName = name;

        // Use the built-in QListWidgetItem text/checkbox/icon; no custom widget.
        // This guarantees the checkbox, icon, and text are aligned by Qt's own
        // delegate layout and avoids all geometry issues with setItemWidget.
        QListWidgetItem *item = new QListWidgetItem(displayName);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(m_enabledSensors.contains(name) ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, name);
        item->setToolTip(displayName);

        QColor c = m_sensorColors.value(name, m_chartWidget->sensorColorFor(name));
        QPixmap pm(16, 16);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(c);
        p.setPen(QPen(c.darker(140), 1));
        p.drawRoundedRect(QRectF(0, 0, 16, 16), 4, 4);
        p.end();
        item->setIcon(QIcon(pm));

        item->setSizeHint(QSize(220, 26));
        m_sensorList->addItem(item);
    };

    // 1) Local group.
    addHeader(QT_TR("GroupLocal"), true);
    const QStringList locals = m_sensorManager.sensorNames();
    for (const QString &n : locals) {
        if (!m_sensorGroup.contains(n)) m_sensorGroup.insert(n, QStringLiteral("__local__"));
        addSensor(n);
    }

    // 2) Remote groups, one per hostname that has sent data.
    // Sort hostnames for stable display.
    QStringList remoteHosts = m_groupOrder;
    remoteHosts.removeAll(QStringLiteral("__local__"));
    std::sort(remoteHosts.begin(), remoteHosts.end());
    for (const QString &host : remoteHosts) {
        addHeader(QStringLiteral("%1: %2").arg(QT_TR("GroupRemote")).arg(host), false, host);
        for (auto it = m_sensorGroup.begin(); it != m_sensorGroup.end(); ++it) {
            if (it.value() == host) addSensor(it.key());
        }
    }

    refreshSensorListColors();
    m_sensorList->blockSignals(false);
}

void MainWindow::refreshSensorListColors()
{
    // Sensor icons are now set directly on the items in populateSensorList,
    // so this function is a no-op. It is kept for API compatibility.
}

void MainWindow::syncSensorCheckboxes()
{
    for (int i = 0; i < m_sensorList->count(); ++i) {
        QListWidgetItem *item = m_sensorList->item(i);
        QString name = item->data(Qt::UserRole).toString();
        if (name.isEmpty()) continue;  // group header row
        item->setCheckState(m_enabledSensors.contains(name) ? Qt::Checked : Qt::Unchecked);
    }
}

void MainWindow::updateStatusBar()
{
    m_statusLabel->setText(QString("%1: %2").arg(QT_TR("SensorCount")).arg(m_sensorManager.sensorNames().size()));
}

void MainWindow::updateAlarmLabels()
{
    if (!m_alarmsEnabled || m_alarmsActive.isEmpty()) {
        m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + QT_TR("AlarmNotSet"));
        m_alarmStatusLabel->setStyleSheet("");
    } else {
        m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + QString("%1").arg(m_alarmsActive.size()));
    }
}

void MainWindow::updateTrayIcon()
{
    if (!m_trayIcon)
        return;
    QIcon target = m_alarmCurrentlyTriggered ? alarmIcon() : normalIcon();
    // Avoid regenerating the icon every tick when the state hasn't changed.
    if (m_trayIcon->icon().cacheKey() != target.cacheKey())
        m_trayIcon->setIcon(target);
}

void MainWindow::checkAlarms()
{
    if (!m_alarmsEnabled || m_alarmsActive.isEmpty()) {
        m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + QT_TR("AlarmNormal"));
        m_alarmStatusLabel->setStyleSheet("");
        return;
    }

    bool triggered = false;
    QStringList triggeredNames;
    for (const QString &name : m_alarmsActive) {
        double v = m_model.latestValue(name);
        double threshold = m_alarmThresholds.value(name, m_chartWidget->property("alarmThreshold").toDouble());
        if (v > threshold) {
            triggered = true;
            triggeredNames << name;
        }
    }

    if (triggered) {
        m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + triggeredNames.join(", ") + "!");
        m_alarmStatusLabel->setStyleSheet("color: red; font-weight: bold;");
        bool stateChanged = !m_alarmCurrentlyTriggered;
        m_alarmCurrentlyTriggered = true;
        if (m_trayIcon) {
            updateTrayIcon();
            if (stateChanged)
                m_trayIcon->showMessage(QT_TR("AlarmStatus"), triggeredNames.join("\n") + " " + QT_TR("AlarmOver"), QSystemTrayIcon::Warning, 3000);
        }
    } else {
        m_alarmStatusLabel->setText(QT_TR("AlarmStatus") + ": " + QT_TR("AlarmNormal"));
        m_alarmStatusLabel->setStyleSheet("color: green;");
        if (m_alarmCurrentlyTriggered) {
            m_alarmCurrentlyTriggered = false;
            if (m_trayIcon)
                updateTrayIcon();
        }
    }
}

void MainWindow::logSnapshot()
{
    if (m_logFilename.isEmpty())
        return;
    QFile f(m_logFilename);
    bool header = !f.exists();
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream s(&f);
        if (header) {
            s << "timestamp";
            for (const QString &name : m_sensorManager.sensorNames())
                s << "," << name;
            s << "\n";
        }
        s << QDateTime::currentDateTime().toString(Qt::ISODate);
        for (const QString &name : m_sensorManager.sensorNames())
            s << "," << m_model.latestValue(name);
        s << "\n";
    }
}

void MainWindow::loadSettings()
{
    QSettings s("QtMonitor", "QtMonitor");
    m_updateIntervalMs = s.value("updateInterval", 40).toInt();
    // Old builds of qtmonitor stored the chart display range under the key
    // "displayRange" with a default of 30 seconds. After we changed the
    // default to 15 seconds, anyone who had run an older build would keep
    // seeing the old 30 s value because QSettings would still return it.
    // Force-rewrite any old default of 30 s to the new 15 s default so
    // upgrades land on the right value automatically; values the user
    // actually picked from the dropdown (15, 30, 45, 60, …) are kept.
    const int oldDefault = 30;
    const int newDefault = 15;
    int savedRange = s.value("displayRange", newDefault).toInt();
    if (savedRange == oldDefault) {
        m_displayRangeSeconds = newDefault;
        s.setValue("displayRange", m_displayRangeSeconds);
    } else {
        m_displayRangeSeconds = savedRange;
    }
    m_dataWindowSeconds = s.value("dataWindow", 24 * 3600).toInt();
    m_maxHistoryPoints = s.value("maxHistoryPoints", 300).toInt();
    m_bufferSizeMb = s.value("bufferSizeMb", 8).toInt();
    m_tempUnit = s.value("celsius", true).toBool() ? 1.0 : 1.8;
    m_tempOffset = s.value("celsius", true).toBool() ? 0.0 : 32.0;
    m_loggingEnabled = s.value("logging", false).toBool();
    m_logFolder = s.value("logFolder", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/QtMonitorLogs").toString();
    m_themeMode = s.value("theme", 2).toInt();
    m_language = static_cast<TranslationManager::Language>(s.value("language", 0).toInt());

    // Migrate legacy "Auto" language: if system is Chinese, default to Chinese.
    if (m_language == TranslationManager::Auto && QLocale::system().name().left(2).toLower() == "zh") {
        m_language = TranslationManager::Chinese;
    }

    m_alarmsEnabled = s.value("alarmsEnabled", true).toBool();
    QStringList alarmList = s.value("alarmsActive").toStringList();
    m_alarmsActive = QSet<QString>(alarmList.begin(), alarmList.end());
    m_alarmThresholds.clear();
    for (const QString &key : s.value("alarmThresholds").toMap().keys())
        m_alarmThresholds[key] = s.value("alarmThresholds").toMap().value(key).toDouble();

    m_remoteSync->setUrl(s.value("remoteUrl", "").toString());
    m_remoteSync->setIntervalMs(s.value("remoteInterval", 1000).toInt());
    m_remoteSync->setEnabled(s.value("remoteEnabled", false).toBool());
    m_remoteSync->setSelectedSensors(s.value("remoteSensors").toStringList());

    // Remote collector settings (incoming data from remote QtMonitor hosts).
    if (m_remoteCollector) {
        m_remoteCollector->setAllowlist(s.value("remoteCollectAllowlist", "").toString());
        m_remoteCollector->setEndpointPath(s.value("remoteCollectPath", "/ingest").toString());
        if (s.value("remoteCollectEnabled", false).toBool())
            m_remoteCollector->start(s.value("remoteCollectPort", 8000).toUInt());
    }
}

void MainWindow::saveSettings()
{
    QSettings s("QtMonitor", "QtMonitor");
    s.setValue("updateInterval", m_updateIntervalMs);
    s.setValue("displayRange", m_displayRangeSeconds);
    s.setValue("dataWindow", m_dataWindowSeconds);
    s.setValue("maxHistoryPoints", m_maxHistoryPoints);
    s.setValue("bufferSizeMb", m_bufferSizeMb);
    s.setValue("celsius", m_tempUnit == 1.0);
    s.setValue("logging", m_loggingEnabled);
    s.setValue("logFolder", m_logFolder);
    s.setValue("theme", m_themeMode);
    s.setValue("language", static_cast<int>(m_language));
    s.setValue("alarmsEnabled", m_alarmsEnabled);
    s.setValue("alarmsActive", QStringList(m_alarmsActive.begin(), m_alarmsActive.end()));
    QMap<QString, QVariant> thMap;
    for (auto it = m_alarmThresholds.begin(); it != m_alarmThresholds.end(); ++it)
        thMap.insert(it.key(), QVariant(it.value()));
    s.setValue("alarmThresholds", thMap);

    s.setValue("remoteUrl", m_remoteSync->url());
    s.setValue("remoteInterval", m_remoteSync->intervalMs());
    s.setValue("remoteEnabled", m_remoteSync->isEnabled());
    s.setValue("remoteSensors", m_remoteSync->selectedSensors());

    if (m_remoteCollector) {
        s.setValue("remoteCollectAllowlist", m_remoteCollector->allowlistText());
        s.setValue("remoteCollectPath", m_remoteCollector->endpointPath());
        s.setValue("remoteCollectPort", m_remoteCollector->port());
        s.setValue("remoteCollectEnabled", m_remoteCollector->isRunning());
    }
}

void MainWindow::applyLanguage()
{
    TranslationManager::instance()->setLanguage(m_language);
}

void MainWindow::applyTheme()
{
    bool effectiveDark = (m_themeMode == 1) || (m_themeMode == 2 && ThemeManager::isSystemDark());
    m_effectiveDark = effectiveDark;
    m_chartWidget->setDarkTheme(effectiveDark);

    QApplication::setPalette(effectiveDark ? ThemeManager::darkPalette() : ThemeManager::lightPalette());
    qApp->setStyleSheet(effectiveDark ? ThemeManager::darkQss() : ThemeManager::lightQss());

    QString fg = effectiveDark ? "color: #e2e8f0;" : "color: #334155;";
    m_statusLabel->setStyleSheet(fg);
    m_uptimeLabel->setStyleSheet(fg);
    m_alarmStatusLabel->setStyleSheet(fg);
    m_recordTimeLabel->setStyleSheet(fg);
    m_remoteStatusLabel->setStyleSheet(fg);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveSettings();
    // The temperature history may live in temporary files the model wrote out
    // when the in-memory buffer filled up. Drop them when the user exits so we
    // never leave stale spill files behind.
    m_model.cleanupSpillFiles();
    if (m_trayIcon && m_trayIcon->isVisible()) {
        hide();
        event->ignore();
    } else {
        event->accept();
    }
}
