#ifndef TEMPERATUREMODEL_H
#define TEMPERATUREMODEL_H

#include <QObject>
#include <QMap>
#include <QVector>
#include <QString>
#include <QReadWriteLock>
#include "sensormanager.h"

class TemperatureModel : public QObject
{
    Q_OBJECT

public:
    explicit TemperatureModel(QObject *parent = nullptr);
    ~TemperatureModel();

    void append(const QVector<SensorReading> &readings, double time);
    void setMaxPoints(int maxPoints);
    int maxPoints() const;
    void clear();
    void clearSensor(const QString &name); // remove one sensor's data and meta

    QMap<QString, QVector<double>> timestamps() const;
    QMap<QString, QVector<double>> values() const;
    // Pointer accessors: return pointers to the internal vectors so the chart
    // widget can avoid a full QMap copy on every paint event. Valid until the
    // next mutation (append / trimToTimeWindow / clear / setMeta). The chart
    // rebuilds its series on dataChanged, so this is safe in the live UI.
    const QVector<double> *timestampsRaw(const QString &name) const;
    const QVector<double> *valuesRaw(const QString &name) const;
    QVector<double> timestampsFor(const QString &name) const;
    QVector<double> valuesFor(const QString &name) const;
    QStringList sensorNames() const;
    bool hasSensor(const QString &name) const;
    double latestValue(const QString &name) const;
    double latestTime(const QString &name) const;
    int pointCount(const QString &name) const;
    int totalPoints() const;

    SensorReading meta(const QString &name) const;
    void setMeta(const QString &name, const SensorReading &meta);

    // Statistics helpers
    double minValue(const QString &name) const;
    double maxValue(const QString &name) const;
    double avgValue(const QString &name) const;

    void exportCsv(const QString &path, const QStringList &names, const QString &unit) const;
    void trimToTimeWindow(double seconds); // Discard data older than latest - seconds
    double latestTimeAny() const;

    // Per-second min/max level-of-detail series. Useful for large display
    // windows where scanning millions of 50ms samples would be too slow.
    const QVector<double> *lodTimesRaw(const QString &name) const;
    const QVector<double> *lodMinRaw(const QString &name) const;
    const QVector<double> *lodMaxRaw(const QString &name) const;

    // Copy-based LOD accessors: safer than raw pointers because they hold the
    // model lock for the entire copy. Includes the currently-open second bucket
    // so the chart can draw up to the latest sample without waiting for a flush.
    void lodData(const QString &name, QVector<double> &times,
                 QVector<double> &values) const;
    void lodData(const QString &name, QVector<double> &times,
                 QVector<double> &minValues, QVector<double> &maxValues) const;

    // Range-restricted LOD accessor. Returns per-second avg/min/max for the
    // interval [tMin, tMax] without loading raw samples. Intended for chart
    // drawing on large time windows where the full 50 ms resolution is
    // unnecessary and the raw data may have been spilled to disk.
    void lodRange(const QString &name, double tMin, double tMax,
                  QVector<double> &times,
                  QVector<double> &avgValues,
                  QVector<double> &minValues,
                  QVector<double> &maxValues) const;

    // Fetch only the currently-open second bucket (the one still being
    // filled with 50 ms samples). O(1). Returns false when no bucket is
    // open (e.g. right after a flush or when the sensor has no data).
    // Intended for the chart to redraw just the rightmost partial column
    // every tick without re-running the full lodRange.
    bool lodOpenBucket(const QString &name, double &outTime,
                       double &outAvg, double &outMin, double &outMax) const;

    // True min/max inside [tMin, tMax] using LOD min/max. Much cheaper than
    // loading and scanning the raw history, while still preserving spikes
    // because the LOD keeps per-second extrema.
    void lodMinMaxForRange(const QString &name, double tMin, double tMax,
                           double &outMin, double &outMax) const;

    // Fast window statistics using LOD data when the window is large. Avoids
    // loading and scanning full-resolution raw samples (or spilled files) for
    // the statistics table on every tick.
    void windowStats(const QString &name, double tMin, double tMax,
                     double &outCurrent, double &outMin,
                     double &outMax, double &outAvg) const;

    // Range query: reads data inside [tMin, tMax] for one sensor, transparently
    // merging spilled (on-disk) history with the in-memory hot data. This is the
    // preferred API for the chart because it only loads the data actually needed
    // for the current display window.
    void readRange(const QString &name, double tMin, double tMax,
                     QVector<double> &times, QVector<double> &values) const;

    // Memory buffer / disk spill configuration.
    // bufferSizeBytes: when in-memory data exceeds this, oldest data is flushed
    // to temporary files in spillDir. Default is 32 MB.
    void setBufferSizeBytes(qint64 bytes);
    qint64 bufferSizeBytes() const;
    void setSpillDirectory(const QString &dir);
    QString spillDirectory() const;

    // Explicitly flush all in-memory data to temporary files. Call this before
    // long operations such as exporting, or when the user stops monitoring.
    void flushToDisk();

    // Remove all temporary spill files. Called automatically on clear() and
    // destruction; the main window also calls it on "Clear Data" and exit.
    void cleanupSpillFiles();

signals:
    void dataChanged();

private:
    QMap<QString, QVector<double>> m_timestamps;
    QMap<QString, QVector<double>> m_values;
    QMap<QString, SensorReading> m_meta;
    mutable QReadWriteLock m_lock;
    int m_maxPoints = 300;

    // Level-of-detail cache: per-second min/max buckets. Rebuilds for large
    // windows (e.g. 48h) would otherwise scan millions of 50ms samples. The
    // LOD keeps one min+max per second so large-window draws stay fast while
    // still preserving every peak and trough. Original data is untouched.
    struct LodBucket {
        double time = 0.0;
        double min = 1e30;
        double max = -1e30;
        double last = 0.0;
        double sum = 0.0;
        int count = 0;
        bool has = false;
    };
    QMap<QString, LodBucket> m_lodCurrent;
    QMap<QString, QVector<double>> m_lodTimes;
    QMap<QString, QVector<double>> m_lodMinValues;
    QMap<QString, QVector<double>> m_lodMaxValues;
    QMap<QString, QVector<double>> m_lodAvgValues;
    QMap<QString, QVector<double>> m_lodLastValues;
    void flushLod(const QString &name);

    // Disk spill management
    struct SpillFile {
        QString path;
        double startTime = 0.0;
        double endTime = 0.0;
    };
    qint64 m_bufferSizeBytes = 8 * 1024 * 1024;
    QString m_spillDir;
    QMap<QString, QVector<SpillFile>> m_spillFiles;
    mutable QReadWriteLock m_spillLock;

    qint64 estimateInMemoryBytes() const;
    void spillToDisk();
    void appendSpillFile(const QString &name, const QVector<double> &times,
                         const QVector<double> &values);
    QVector<SpillFile> filesForRange(const QString &name, double tMin, double tMax) const;
    bool loadSpillFile(const QString &path, QVector<double> &times,
                       QVector<double> &values) const;
    void trimSpillToWindow(double cutoff);
    QString ensureSpillDir() const;
};

#endif // TEMPERATUREMODEL_H
