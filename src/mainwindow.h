#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QSystemTrayIcon>
#include <QElapsedTimer>
#include <QDateTime>
#include <QSet>
#include <QMap>
#include <QColor>
#include "sensormanager.h"
#include "temperaturemodel.h"
#include "chartwidget.h"
#include "statistictablewidget.h"
#include "remotesyncmanager.h"
#include "remotecollector.h"
#include "translationmanager.h"

class QComboBox;
class QPushButton;
class QLabel;
class QSlider;
class QProgressBar;
class QMenu;
class QListWidget;
class QListWidgetItem;
class QGroupBox;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private slots:
    void onUpdateTimer();
    void onSensorSelectionChanged();
    void onDisplayRangeChanged(int index);
    void onToggleMonitoring();
    void onExportDialog();
    void onSettings();
    void onAlarms();
    void onAbout();
    void onRemoteSync();
    void onToggleTray();
    void onAppIconActivated(QSystemTrayIcon::ActivationReason reason);
    void onShowAllClicked();
    void onHideAllClicked();
    void onShowStatistics();
    void onToggleLogging();
    void onOpenLogFolder();
    void onSliderMoved(int value);
    void onAlarmTimeout();
    void onViewCurrent();
    void onSensorCheckboxChanged(QListWidgetItem *item);
    void onChartSensorSelected(const QString &sensor);
    void onChartSensorColorChanged(const QString &sensor, const QColor &color);
    void onThemeChanged();
    void onStartRemote();
    void onStopRemote();
    void onStartRemoteCollect();
    void onStopRemoteCollect();
    void onClearData();
    void onLanguageChanged();
    void onRemoteCollectSettings();
    void onRemoteReadingsReceived(const QString &hostname, const QVector<SensorReading> &readings);
    void onSetTimeWindow();
    void onRefreshLocalSensors();
    void onRemoveRemoteHost(const QString &host);
    void onRefreshRemoteHost(const QString &host);
    void onSensorListContextMenu(const QPoint &pos);

private:
    void setupUi();
    void setupMenu();
    void setupTray();
    void populateSensorList();
    void syncSensorCheckboxes();
    void updateStatusBar();
    void updateAlarmLabels();
    void checkAlarms();
    void logSnapshot();
    void loadSettings();
    void saveSettings();
    void applyTheme();
    void applyLanguage();
    void retranslateUi();
    void updateMinimumWidth();
    // Resize the display-range combobox so its LONGEST option text (in the
    // current language) fits without truncation. Drives updateMinimumWidth.
    void updateTimeWindowComboWidth();
    void refreshSensorListColors();
    void updateTrayIcon();
    // Local sensors followed by remote sensors grouped by host (stable order).
    // This is the single source of truth for "all known sensor names" used by
    // Show-All, the chart's canonical color list, and the Sensor List itself.
    QStringList allKnownSensorNames() const;
    QStringList visibleSensorNames() const;

    TemperatureModel m_model;
    SensorManager m_sensorManager;
    ChartWidget *m_chartWidget = nullptr;
    StatisticTableWidget *m_statisticWidget = nullptr;

    QComboBox *m_sensorCombo = nullptr;
    QComboBox *m_timeWindowCombo = nullptr;
    QLabel *m_selectedSensorLabel = nullptr;
    QLabel *m_timeWindowLabel = nullptr;
    QPushButton *m_startStopBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QPushButton *m_settingsBtn = nullptr;
    QPushButton *m_alarmBtn = nullptr;
    QPushButton *m_logBtn = nullptr;
    QPushButton *m_startRemoteBtn = nullptr;
    QPushButton *m_stopRemoteBtn = nullptr;
    QLabel *m_updateIntervalLabel = nullptr;
    QLabel *m_updateLabel = nullptr;
    QSlider *m_updateSlider = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QListWidget *m_sensorList = nullptr;
    QGroupBox *m_sensorListGroup = nullptr;
    QGroupBox *m_controlGroup = nullptr;
    QGroupBox *m_configGroup = nullptr;
    QPushButton *m_showAllBtn = nullptr;
    QPushButton *m_hideAllBtn = nullptr;

    QLabel *m_statusLabel = nullptr;
    QLabel *m_uptimeLabel = nullptr;
    QLabel *m_alarmStatusLabel = nullptr;
    QLabel *m_recordTimeLabel = nullptr;
    QLabel *m_remoteStatusLabel = nullptr;
    QLabel *m_remoteCollectStatusLabel = nullptr;

    QTimer *m_updateTimer = nullptr;
    QTimer *m_alarmTimer = nullptr;
    QSystemTrayIcon *m_trayIcon = nullptr;
    QMenu *m_trayMenu = nullptr;
    QElapsedTimer m_elapsedTimer;
    // Last time (seconds, same epoch as m_elapsedTimer) we ran
    // trimToTimeWindow. Throttled to ~1 Hz because trimming walks every
    // sensor's timestamp vector.
    double m_lastTrimTime = -1e9;

    bool m_isMonitoring = false;
    int m_updateIntervalMs = 40;
    int m_displayRangeSeconds = 15;   // chart display range (control bar dropdown)
    int m_dataWindowSeconds = 24 * 3600;     // data retention / statistics table window (default 24h)
    double m_tempUnit = 1.0;
    double m_tempOffset = 0.0;
    int m_maxHistoryPoints = 300;
    int m_bufferSizeMb = 8;
    int m_themeMode = 2;
    bool m_effectiveDark = false;
    TranslationManager::Language m_language = TranslationManager::Auto;
    QDateTime m_startRecordTime;

    bool m_loggingEnabled = false;
    QString m_logFolder;
    QString m_logFilename;

    bool m_alarmsEnabled = true;
    QSet<QString> m_alarmsActive;
    QMap<QString, double> m_alarmThresholds;
    QSet<QString> m_enabledSensors;
    QMap<QString, QColor> m_sensorColors;
    RemoteSyncManager *m_remoteSync = nullptr;
    RemoteCollector *m_remoteCollector = nullptr;
    // Maps a sensor featureName to the group it belongs to in the Sensor
    // List: the local host group or a remote hostname group.
    QMap<QString, QString> m_sensorGroup;
    // Tracks which host groups exist so the Sensor List shows one group per
    // remote hostname plus a "Local" group. Ordered for stable display.
    QStringList m_groupOrder;
    // True when an alarm is currently triggered (used for tray icon badge).
    bool m_alarmCurrentlyTriggered = false;
};

#endif // MAINWINDOW_H
