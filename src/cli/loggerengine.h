#ifndef LOGGERENGINE_H
#define LOGGERENGINE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QTimer>
#include <QMap>
#include <QVector>
#include <QPair>
#include <QMutex>
#include <QElapsedTimer>
#include "sensormanager.h"

// LoggerEngine: in-process temperature logger used by `mon-cli logger`.
//
// Periodically samples SensorManager into a bounded in-memory ring buffer
// (default 8 MB), tracks per-sensor running min/max/avg, and periodically
// writes a small JSON status file (default /run/mon-cli/logger.status) that
// other mon-cli processes (monitor / status) read to display the logger's
// live state.
//
// On shutdown (planned duration reached, or SIGTERM from systemctl stop) it
// dumps the buffered samples to a CSV file compatible with the GUI's
// exportCsv format: `timestamp(s),<sensor>(<unit>),...`.
class LoggerEngine : public QObject
{
    Q_OBJECT
public:
    struct Options {
        QString outputDir  = QStringLiteral("/var/log/mon-cli");
        QString statusFile = QStringLiteral("/run/mon-cli/logger.status");
        qint64 durationMs  = -1;            // <=0: run until stopped
        int    intervalMs  = 100;
        size_t cacheBytes  = 8 * 1024 * 1024;
        bool   includeStats = false;        // append avg/min/max columns
        QStringList sensors;                // empty = all detected
    };

    explicit LoggerEngine(const Options &opt, SensorManager *mgr, QObject *parent = nullptr);
    ~LoggerEngine() override;

    bool start();
    void stopAndFlush();

    bool running() const { return m_running; }
    QString csvPath() const { return m_csvPath; }

    // Read the status file written by any running logger instance. Returns
    // true if the file existed and parsed cleanly.
    static bool readStatus(const QString &path, QMap<QString, QString> &out);

signals:
    void logMessage(const QString &line);
    // Emitted after stopAndFlush() has written the CSV (or failed to).
    // The CLI host uses this to quit the event loop.
    void finished();

private slots:
    void sampleTick();
    void writeStatusTick();

private:
    struct Sample { double tSec; double value; };
    struct Series {
        QVector<Sample> samples;
        double minV = 0.0;
        double maxV = 0.0;
        double sumV = 0.0;
        qint64 count = 0;
        double lastV = 0.0;
        QString unit = QStringLiteral("°C");
    };

    void appendSample(const QString &name, double tSec, double value, const QString &unit);
    void evictOldestIfNeeded(size_t incomingBytes);
    bool exportCsv();
    void writeStatus();
    void removeStatus();

    Options m_opt;
    SensorManager *m_mgr = nullptr;   // borrowed, not owned
    bool m_running = false;
    QTimer m_sampleTimer;
    QTimer m_statusTimer;
    QElapsedTimer m_elapsed{};
    QDateTime m_startUtc;
    QDateTime m_targetStopUtc;
    QMap<QString, Series> m_series;
    QStringList m_order;         // stable sensor order
    size_t m_usedBytes = 0;
    QString m_csvPath;
};

#endif // LOGGERENGINE_H
