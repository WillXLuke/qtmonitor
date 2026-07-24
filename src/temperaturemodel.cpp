#include "temperaturemodel.h"
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QSet>
#include <QList>
#include <QDir>
#include <QStandardPaths>
#include <QDataStream>
#include <algorithm>

static constexpr quint64 SPILL_MAGIC = 0x51544D4F4E69746FUL; // 'QtMonito' LE
static constexpr quint32 SPILL_VERSION = 1;

TemperatureModel::TemperatureModel(QObject *parent)
    : QObject(parent)
{
    m_spillDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/QtMonitorSpill";
}

TemperatureModel::~TemperatureModel()
{
    cleanupSpillFiles();
}

qint64 TemperatureModel::estimateInMemoryBytes() const
{
    // Very rough estimate: two doubles per point + QVector overhead.
    qint64 total = 0;
    for (auto it = m_timestamps.constBegin(); it != m_timestamps.constEnd(); ++it) {
        int n = it.value().size();
        total += qint64(n) * sizeof(double) * 2;
    }
    return total;
}

QString TemperatureModel::ensureSpillDir() const
{
    QDir().mkpath(m_spillDir);
    return m_spillDir;
}

void TemperatureModel::appendSpillFile(const QString &name, const QVector<double> &times,
                                       const QVector<double> &values)
{
    if (times.isEmpty()) return;
    Q_ASSERT(times.size() == values.size());

    QString dir = ensureSpillDir();
    QString fileName = QStringLiteral("%1/%2_%3_%4.bin")
                           .arg(dir)
                           .arg(QString::number(qHash(name), 16))
                           .arg(times.first(), 0, 'f', 6)
                           .arg(times.last(), 0, 'f', 6);
    QFile f(fileName);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QDataStream ds(&f);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << SPILL_MAGIC;
    ds << SPILL_VERSION;
    ds << qint32(times.size());
    for (double t : times) ds << t;
    for (double v : values) ds << v;
    f.close();

    SpillFile sf;
    sf.path = fileName;
    sf.startTime = times.first();
    sf.endTime = times.last();
    QWriteLocker spillLocker(&m_spillLock);
    m_spillFiles[name].append(sf);
}

bool TemperatureModel::loadSpillFile(const QString &path, QVector<double> &times,
                                     QVector<double> &values) const
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QDataStream ds(&f);
    ds.setByteOrder(QDataStream::LittleEndian);
    quint64 magic = 0;
    quint32 version = 0;
    qint32 count = 0;
    ds >> magic >> version >> count;
    if (magic != SPILL_MAGIC || version != SPILL_VERSION || count < 0 || count > 100000000)
        return false;
    times.resize(count);
    values.resize(count);
    for (int i = 0; i < count; ++i) ds >> times[i];
    for (int i = 0; i < count; ++i) ds >> values[i];
    return ds.status() == QDataStream::Ok;
}

QVector<TemperatureModel::SpillFile> TemperatureModel::filesForRange(const QString &name,
                                                                      double tMin, double tMax) const
{
    QReadLocker spillLocker(&m_spillLock);
    QVector<SpillFile> out;
    auto it = m_spillFiles.constFind(name);
    if (it == m_spillFiles.constEnd()) return out;
    for (const SpillFile &sf : it.value()) {
        if (sf.endTime < tMin || sf.startTime > tMax)
            continue;
        out.append(sf);
    }
    return out;
}

void TemperatureModel::readRange(const QString &name, double tMin, double tMax,
                                   QVector<double> &times, QVector<double> &values) const
{
    times.clear();
    values.clear();

    QReadLocker locker(&m_lock);
    const QVector<double> &memTs = m_timestamps.value(name);
    const QVector<double> &memVs = m_values.value(name);

    // Load spilled data for the requested range.
    QVector<SpillFile> files = filesForRange(name, tMin, tMax);
    for (const SpillFile &sf : files) {
        QVector<double> fTimes, fValues;
        if (!loadSpillFile(sf.path, fTimes, fValues))
            continue;
        for (int i = 0; i < fTimes.size(); ++i) {
            if (fTimes[i] >= tMin && fTimes[i] <= tMax) {
                times.append(fTimes[i]);
                values.append(fValues[i]);
            }
        }
    }

    // Merge in-memory data. Spill files always contain older data than the
    // in-memory vectors, so the two ranges are non-overlapping in practice, but
    // we still filter by range to be safe.
    int memStart = 0;
    if (!memTs.isEmpty()) {
        auto it = std::lower_bound(memTs.constBegin(), memTs.constEnd(), tMin);
        memStart = int(it - memTs.constBegin());
        if (memStart > 0) --memStart; // keep one point before the window for continuity
    }
    for (int i = memStart; i < memTs.size(); ++i) {
        if (memTs[i] > tMax) break;
        times.append(memTs[i]);
        values.append(memVs[i]);
    }
}

void TemperatureModel::spillToDisk()
{
    QWriteLocker locker(&m_lock);
    qint64 total = estimateInMemoryBytes();
    // Only spill when we are clearly over the limit. Using a small margin
    // (10%) avoids re-spilling on every single append when the buffer is
    // already full.
    if (total <= qint64(m_bufferSizeBytes * 1.1))
        return;

    // Determine how many bytes we need to move to disk. We aim to bring the
    // in-memory footprint down to 75% of the configured buffer.
    qint64 target = m_bufferSizeBytes * 3 / 4;
    qint64 toRemove = total - target;
    if (toRemove <= 0)
        return;

    // Find the cutoff time such that data older than it accounts for at
    // least toRemove bytes. We look at the oldest timestamp across all
    // sensors and walk forward in time.
    double oldest = 1e300;
    double latest = 0;
    for (auto it = m_timestamps.constBegin(); it != m_timestamps.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            oldest = qMin(oldest, it.value().first());
            latest = qMax(latest, it.value().last());
        }
    }
    if (oldest >= latest)
        return;

    // Binary-search the cutoff time. Each sample is ~2 doubles = 16 bytes.
    double lo = oldest, hi = latest;
    double cutoff = latest;
    for (int iter = 0; iter < 30; ++iter) {
        double mid = 0.5 * (lo + hi);
        qint64 removed = 0;
        for (auto it = m_timestamps.constBegin(); it != m_timestamps.constEnd(); ++it) {
            const QVector<double> &ts = it.value();
            auto itKeep = std::lower_bound(ts.constBegin(), ts.constEnd(), mid);
            removed += qint64(itKeep - ts.constBegin()) * sizeof(double) * 2;
        }
        if (removed >= toRemove) {
            cutoff = mid;
            hi = mid;
        } else {
            lo = mid;
        }
        if (hi - lo < 1.0)
            break;
    }

    // Spill everything older than the cutoff in one pass per sensor, creating
    // reasonably large files instead of many tiny half-spill fragments.
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        const QString &name = it.key();
        QVector<double> &ts = it.value();
        QVector<double> &vs = m_values[name];
        if (ts.isEmpty()) continue;

        auto itKeep = std::lower_bound(ts.constBegin(), ts.constEnd(), cutoff);
        int spillCount = int(itKeep - ts.constBegin());
        if (spillCount <= 0) continue;

        // Avoid creating a huge number of tiny spill files: if the amount to
        // spill is small, wait until the next call.
        if (spillCount < 64) continue;

        QVector<double> spillTs, spillVs;
        spillTs.reserve(spillCount);
        spillVs.reserve(spillCount);
        for (int i = 0; i < spillCount; ++i) {
            spillTs.append(ts[i]);
            spillVs.append(vs[i]);
        }
        appendSpillFile(name, spillTs, spillVs);

        ts.erase(ts.begin(), ts.begin() + spillCount);
        vs.erase(vs.begin(), vs.begin() + spillCount);
    }
}

void TemperatureModel::flushToDisk()
{
    QWriteLocker locker(&m_lock);
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        const QString &name = it.key();
        QVector<double> &ts = it.value();
        QVector<double> &vs = m_values[name];
        if (ts.isEmpty()) continue;
        appendSpillFile(name, ts, vs);
        ts.clear();
        vs.clear();
    }
    // LOD caches are also only in-memory; keep them small, flush to model as needed.
    for (auto it = m_lodCurrent.begin(); it != m_lodCurrent.end(); ++it)
        flushLod(it.key());
}

void TemperatureModel::cleanupSpillFiles()
{
    QWriteLocker spillLocker(&m_spillLock);
    for (auto it = m_spillFiles.begin(); it != m_spillFiles.end(); ++it) {
        for (const SpillFile &sf : it.value())
            QFile::remove(sf.path);
    }
    m_spillFiles.clear();
}

void TemperatureModel::setBufferSizeBytes(qint64 bytes)
{
    QWriteLocker locker(&m_lock);
    m_bufferSizeBytes = qMax(qint64(8 * 1024 * 1024), bytes);
    locker.unlock();
    spillToDisk();
}

qint64 TemperatureModel::bufferSizeBytes() const
{
    QReadLocker locker(&m_lock);
    return m_bufferSizeBytes;
}

void TemperatureModel::setSpillDirectory(const QString &dir)
{
    QWriteLocker locker(&m_lock);
    m_spillDir = dir;
}

QString TemperatureModel::spillDirectory() const
{
    QReadLocker locker(&m_lock);
    return m_spillDir;
}

void TemperatureModel::append(const QVector<SensorReading> &readings, double time)
{
    {
        QWriteLocker locker(&m_lock);
        for (const SensorReading &r : readings) {
            if (!r.valid) continue;
            m_timestamps[r.featureName].append(time);
            m_values[r.featureName].append(r.value);
            LodBucket &b = m_lodCurrent[r.featureName];
            int sec = int(time);
            if (!b.has || sec != int(b.time)) {
                if (b.has) {
                    m_lodTimes[r.featureName].append(b.time);
                    m_lodMinValues[r.featureName].append(b.min);
                    m_lodMaxValues[r.featureName].append(b.max);
                    m_lodAvgValues[r.featureName].append(b.sum / qMax(1, b.count));
                    m_lodLastValues[r.featureName].append(b.last);
                }
                b.time = sec;
                b.min = b.max = b.last = r.value;
                b.sum = r.value;
                b.count = 1;
                b.has = true;
            } else {
                b.min = qMin(b.min, r.value);
                b.max = qMax(b.max, r.value);
                b.last = r.value;
                b.sum += r.value;
                ++b.count;
            }
        }
    }
    emit dataChanged();
    spillToDisk();
}

void TemperatureModel::flushLod(const QString &name)
{
    LodBucket &b = m_lodCurrent[name];
    if (b.has) {
        m_lodTimes[name].append(b.time);
        m_lodMinValues[name].append(b.min);
        m_lodMaxValues[name].append(b.max);
        m_lodAvgValues[name].append(b.sum / qMax(1, b.count));
        m_lodLastValues[name].append(b.last);
        b.has = false;
    }
}

void TemperatureModel::trimToTimeWindow(double seconds)
{
    if (seconds <= 0) {
        // No trimming when window is "all"
        return;
    }
    QWriteLocker locker(&m_lock);
    // Compute latest time while already holding the write lock; calling the
    // public latestTimeAny() here would re-enter the lock and deadlock with
    // QReadWriteLock.
    double latest = 0;
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        if (!it.value().isEmpty())
            latest = qMax(latest, it.value().last());
    }
    {
        QReadLocker spillLocker(&m_spillLock);
        for (auto it = m_spillFiles.constBegin(); it != m_spillFiles.constEnd(); ++it) {
            for (const SpillFile &sf : it.value())
                latest = qMax(latest, sf.endTime);
        }
    }
    double cutoff = latest - seconds;
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        QVector<double> &ts = it.value();
        QVector<double> &vs = m_values[it.key()];
        if (ts.isEmpty() || ts.first() >= cutoff)
            continue;
        // Times are chronological; binary-search the first index >= cutoff
        // and erase the whole prefix in one move instead of repeated
        // removeFirst() (which is O(n) per call and O(n^2) per tick).
        auto itKeep = std::lower_bound(ts.constBegin(), ts.constEnd(), cutoff);
        int drop = int(itKeep - ts.constBegin());
        if (drop > 0) {
            ts.erase(ts.begin(), ts.begin() + drop);
            vs.erase(vs.begin(), vs.begin() + drop);
        }
        // Trim LOD to match.
        QString name = it.key();
        flushLod(name);
        QVector<double> &lodTs = m_lodTimes[name];
        QVector<double> &lodMin = m_lodMinValues[name];
        QVector<double> &lodMax = m_lodMaxValues[name];
        if (!lodTs.isEmpty() && lodTs.first() < cutoff) {
            auto lodKeep = std::lower_bound(lodTs.constBegin(), lodTs.constEnd(), cutoff);
            int lodDrop = int(lodKeep - lodTs.constBegin());
            if (lodDrop > 0) {
                lodTs.erase(lodTs.begin(), lodTs.begin() + lodDrop);
                lodMin.erase(lodMin.begin(), lodMin.begin() + lodDrop);
                lodMax.erase(lodMax.begin(), lodMax.begin() + lodDrop);
            }
        }
    }
    trimSpillToWindow(cutoff);
    locker.unlock();
    emit dataChanged();
}

void TemperatureModel::trimSpillToWindow(double cutoff)
{
    QWriteLocker spillLocker(&m_spillLock);
    for (auto it = m_spillFiles.begin(); it != m_spillFiles.end(); ++it) {
        QVector<SpillFile> &files = it.value();
        QVector<SpillFile> remaining;
        for (const SpillFile &sf : files) {
            if (sf.endTime < cutoff) {
                QFile::remove(sf.path);
            } else {
                remaining.append(sf);
            }
        }
        files = remaining;
    }
}

void TemperatureModel::setMaxPoints(int maxPoints)
{
    QWriteLocker locker(&m_lock);
    m_maxPoints = qMax(2, maxPoints);
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        int excess = it.value().size() - m_maxPoints;
        if (excess > 0) {
            it.value().erase(it.value().begin(), it.value().begin() + excess);
            m_values[it.key()].erase(m_values[it.key()].begin(),
                                     m_values[it.key()].begin() + excess);
        }
    }
    locker.unlock();
    emit dataChanged();
}

int TemperatureModel::maxPoints() const
{
    QReadLocker locker(&m_lock);
    return m_maxPoints;
}

void TemperatureModel::clear()
{
    QWriteLocker locker(&m_lock);
    m_timestamps.clear();
    m_values.clear();
    m_meta.clear();
    m_lodCurrent.clear();
    m_lodTimes.clear();
    m_lodMinValues.clear();
    m_lodMaxValues.clear();
    m_lodAvgValues.clear();
    m_lodLastValues.clear();
    locker.unlock();
    cleanupSpillFiles();
    emit dataChanged();
}

void TemperatureModel::clearSensor(const QString &name)
{
    QWriteLocker locker(&m_lock);
    m_timestamps.remove(name);
    m_values.remove(name);
    m_meta.remove(name);
    m_lodCurrent.remove(name);
    m_lodTimes.remove(name);
    m_lodMinValues.remove(name);
    m_lodMaxValues.remove(name);
    m_lodAvgValues.remove(name);
    m_lodLastValues.remove(name);
    // Remove any spill files for this sensor.
    {
        QWriteLocker spillLocker(&m_spillLock);
        auto it = m_spillFiles.find(name);
        if (it != m_spillFiles.end()) {
            for (const SpillFile &sf : it.value())
                QFile::remove(sf.path);
            m_spillFiles.erase(it);
        }
    }
    locker.unlock();
    emit dataChanged();
}

QMap<QString, QVector<double>> TemperatureModel::timestamps() const
{
    QReadLocker locker(&m_lock);
    QMap<QString, QVector<double>> out;
    for (auto it = m_timestamps.constBegin(); it != m_timestamps.constEnd(); ++it) {
        QVector<double> t, v;
        readRange(it.key(), -1e300, 1e300, t, v);
        out[it.key()] = t;
    }
    return out;
}

QMap<QString, QVector<double>> TemperatureModel::values() const
{
    QReadLocker locker(&m_lock);
    QMap<QString, QVector<double>> out;
    for (auto it = m_timestamps.constBegin(); it != m_timestamps.constEnd(); ++it) {
        QVector<double> t, v;
        readRange(it.key(), -1e300, 1e300, t, v);
        out[it.key()] = v;
    }
    return out;
}

QVector<double> TemperatureModel::timestampsFor(const QString &name) const
{
    QVector<double> t, v;
    readRange(name, -1e300, 1e300, t, v);
    return t;
}

const QVector<double> *TemperatureModel::timestampsRaw(const QString &name) const
{
    QReadLocker locker(&m_lock);
    auto it = m_timestamps.find(name);
    if (it == m_timestamps.end()) return nullptr;
    return &it.value();
}

const QVector<double> *TemperatureModel::valuesRaw(const QString &name) const
{
    QReadLocker locker(&m_lock);
    auto it = m_values.find(name);
    if (it == m_values.end()) return nullptr;
    return &it.value();
}

const QVector<double> *TemperatureModel::lodTimesRaw(const QString &name) const
{
    QReadLocker locker(&m_lock);
    auto it = m_lodTimes.find(name);
    if (it == m_lodTimes.end()) return nullptr;
    return &it.value();
}

const QVector<double> *TemperatureModel::lodMinRaw(const QString &name) const
{
    QReadLocker locker(&m_lock);
    auto it = m_lodMinValues.find(name);
    if (it == m_lodMinValues.end()) return nullptr;
    return &it.value();
}

const QVector<double> *TemperatureModel::lodMaxRaw(const QString &name) const
{
    QReadLocker locker(&m_lock);
    auto it = m_lodMaxValues.find(name);
    if (it == m_lodMaxValues.end()) return nullptr;
    return &it.value();
}

void TemperatureModel::lodData(const QString &name, QVector<double> &times,
                                 QVector<double> &values) const
{
    QReadLocker locker(&m_lock);
    times.clear();
    values.clear();

    auto tIt = m_lodTimes.constFind(name);
    auto avgIt = m_lodAvgValues.constFind(name);
    auto lastIt = m_lodLastValues.constFind(name);
    if (tIt == m_lodTimes.constEnd() || avgIt == m_lodAvgValues.constEnd() || lastIt == m_lodLastValues.constEnd())
        return;

    int n = tIt.value().size();
    times.reserve(n + 1);
    values.reserve(n + 1);
    times = tIt.value();
    values = avgIt.value();          // closed buckets: average value

    auto curIt = m_lodCurrent.constFind(name);
    if (curIt != m_lodCurrent.constEnd() && curIt.value().has) {
        times.append(curIt.value().time);
        values.append(lastIt.value().isEmpty() ? curIt.value().last : lastIt.value().last());
    }
}

void TemperatureModel::lodData(const QString &name, QVector<double> &times,
                                 QVector<double> &minValues, QVector<double> &maxValues) const
{
    QReadLocker locker(&m_lock);
    times.clear();
    minValues.clear();
    maxValues.clear();

    auto tIt = m_lodTimes.constFind(name);
    auto minIt = m_lodMinValues.constFind(name);
    auto maxIt = m_lodMaxValues.constFind(name);
    if (tIt == m_lodTimes.constEnd() || minIt == m_lodMinValues.constEnd() || maxIt == m_lodMaxValues.constEnd())
        return;

    int n = tIt.value().size();
    times.reserve(n + 1);
    minValues.reserve(n + 1);
    maxValues.reserve(n + 1);
    times = tIt.value();
    minValues = minIt.value();
    maxValues = maxIt.value();

    auto curIt = m_lodCurrent.constFind(name);
    if (curIt != m_lodCurrent.constEnd() && curIt.value().has) {
        times.append(curIt.value().time);
        minValues.append(curIt.value().min);
        maxValues.append(curIt.value().max);
    }
}

// Return per-second avg/min/max restricted to [tMin, tMax]. This is the
// fast path for large chart windows: it never touches raw samples and never
// loads spilled files.
void TemperatureModel::lodRange(const QString &name, double tMin, double tMax,
                                QVector<double> &times,
                                QVector<double> &avgValues,
                                QVector<double> &minValues,
                                QVector<double> &maxValues) const
{
    times.clear();
    avgValues.clear();
    minValues.clear();
    maxValues.clear();

    QReadLocker locker(&m_lock);
    auto tIt = m_lodTimes.constFind(name);
    auto avgIt = m_lodAvgValues.constFind(name);
    auto minIt = m_lodMinValues.constFind(name);
    auto maxIt = m_lodMaxValues.constFind(name);
    if (tIt == m_lodTimes.constEnd() || avgIt == m_lodAvgValues.constEnd()
        || minIt == m_lodMinValues.constEnd() || maxIt == m_lodMaxValues.constEnd())
        return;

    // Closed buckets.
    const QVector<double> &allTimes = tIt.value();
    const QVector<double> &allAvg = avgIt.value();
    const QVector<double> &allMin = minIt.value();
    const QVector<double> &allMax = maxIt.value();

    auto lo = std::lower_bound(allTimes.constBegin(), allTimes.constEnd(), tMin);
    auto hi = std::upper_bound(allTimes.constBegin(), allTimes.constEnd(), tMax);
    int iLo = int(lo - allTimes.constBegin());
    int iHi = int(hi - allTimes.constBegin());
    if (iLo > 0) --iLo; // keep one point before for continuity
    iHi = qMin(iHi + 1, allTimes.size()); // keep one after

    int n = iHi - iLo;
    times.reserve(n + 1);
    avgValues.reserve(n + 1);
    minValues.reserve(n + 1);
    maxValues.reserve(n + 1);

    for (int i = iLo; i < iHi; ++i) {
        times.append(allTimes[i]);
        avgValues.append(allAvg[i]);
        minValues.append(allMin[i]);
        maxValues.append(allMax[i]);
    }

    // Include the currently-open second bucket so the chart can draw up to
    // the latest sample without waiting for a flush.
    auto curIt = m_lodCurrent.constFind(name);
    if (curIt != m_lodCurrent.constEnd() && curIt.value().has
        && curIt.value().time >= tMin && curIt.value().time <= tMax) {
        times.append(curIt.value().time);
        avgValues.append(curIt.value().sum / qMax(1, curIt.value().count));
        minValues.append(curIt.value().min);
        maxValues.append(curIt.value().max);
    }
}

bool TemperatureModel::lodOpenBucket(const QString &name, double &outTime,
                                     double &outAvg, double &outMin, double &outMax) const
{
    QReadLocker locker(&m_lock);
    auto it = m_lodCurrent.constFind(name);
    if (it == m_lodCurrent.constEnd() || !it.value().has)
        return false;
    const LodBucket &b = it.value();
    outTime = b.time;
    outAvg  = b.count > 0 ? b.sum / b.count : b.last;
    outMin  = b.min;
    outMax  = b.max;
    return true;
}

// True min/max inside [tMin, tMax] using the per-second LOD min/max arrays.
// Cheaper than loading raw history, and preserves spikes because each LOD
// bucket keeps the extrema of all samples that fell in that second.
void TemperatureModel::lodMinMaxForRange(const QString &name, double tMin, double tMax,
                                         double &outMin, double &outMax) const
{
    outMin = 1e300;
    outMax = -1e300;

    QVector<double> times, avg, minV, maxV;
    lodRange(name, tMin, tMax, times, avg, minV, maxV);
    if (times.isEmpty()) {
        outMin = 0.0;
        outMax = 100.0;
        return;
    }
    for (int i = 0; i < minV.size(); ++i) {
        outMin = qMin(outMin, minV[i]);
        outMax = qMax(outMax, maxV[i]);
    }
}

void TemperatureModel::windowStats(const QString &name, double tMin, double tMax,
                                   double &outCurrent, double &outMin,
                                   double &outMax, double &outAvg) const
{
    outCurrent = 0.0;
    outMin = 0.0;
    outMax = 0.0;
    outAvg = 0.0;

    // For windows larger than 5 minutes use the per-second LOD data. This
    // keeps the statistics table fast even when the raw history has been
    // spilled to disk.
    const bool useLod = (tMax - tMin) >= 300.0;

    QVector<double> ts, vs;
    if (useLod) {
        QVector<double> avg, minV, maxV;
        lodRange(name, tMin, tMax, ts, avg, minV, maxV);
        vs = avg;
    } else {
        readRange(name, tMin, tMax, ts, vs);
    }

    int n = ts.size();
    if (n == 0)
        return;

    outCurrent = vs.last();
    outMin = outMax = vs.first();
    double sum = 0.0;
    int cnt = 0;
    for (int i = 0; i < n; ++i) {
        double v = vs[i];
        outMin = qMin(outMin, v);
        outMax = qMax(outMax, v);
        sum += v;
        ++cnt;
    }
    outAvg = cnt > 0 ? sum / cnt : 0.0;
}

QVector<double> TemperatureModel::valuesFor(const QString &name) const
{
    QVector<double> t, v;
    readRange(name, -1e300, 1e300, t, v);
    return v;
}

QStringList TemperatureModel::sensorNames() const
{
    QReadLocker locker(&m_lock);
    QStringList out = m_timestamps.keys();
    QReadLocker spillLocker(&m_spillLock);
    for (auto it = m_spillFiles.constBegin(); it != m_spillFiles.constEnd(); ++it) {
        if (!out.contains(it.key()))
            out.append(it.key());
    }
    return out;
}

bool TemperatureModel::hasSensor(const QString &name) const
{
    QReadLocker locker(&m_lock);
    if (m_timestamps.contains(name)) return true;
    QReadLocker spillLocker(&m_spillLock);
    return m_spillFiles.contains(name);
}

double TemperatureModel::latestValue(const QString &name) const
{
    QReadLocker locker(&m_lock);
    const QVector<double> &v = m_values.value(name);
    return v.isEmpty() ? 0.0 : v.last();
}

double TemperatureModel::latestTime(const QString &name) const
{
    QReadLocker locker(&m_lock);
    double memLatest = 0.0;
    const QVector<double> &v = m_timestamps.value(name);
    if (!v.isEmpty()) memLatest = v.last();

    QReadLocker spillLocker(&m_spillLock);
    auto it = m_spillFiles.constFind(name);
    if (it != m_spillFiles.constEnd()) {
        for (const SpillFile &sf : it.value())
            memLatest = qMax(memLatest, sf.endTime);
    }
    return memLatest;
}

int TemperatureModel::pointCount(const QString &name) const
{
    QReadLocker locker(&m_lock);
    int count = m_timestamps.value(name).size();
    QReadLocker spillLocker(&m_spillLock);
    auto it = m_spillFiles.constFind(name);
    if (it != m_spillFiles.constEnd()) {
        for (const SpillFile &sf : it.value()) {
            // File header is 16 bytes; each point is two doubles (16 bytes).
            // This avoids loading the entire spill file just to count rows.
            QFileInfo fi(sf.path);
            qint64 bytes = fi.size();
            if (bytes > 16)
                count += int((bytes - 16) / 16);
        }
    }
    return count;
}

int TemperatureModel::totalPoints() const
{
    QReadLocker locker(&m_lock);
    int sum = 0;
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it)
        sum += it.value().size();
    QReadLocker spillLocker(&m_spillLock);
    for (auto it = m_spillFiles.constBegin(); it != m_spillFiles.constEnd(); ++it) {
        for (const SpillFile &sf : it.value()) {
            QFileInfo fi(sf.path);
            qint64 bytes = fi.size();
            if (bytes > 16)
                sum += int((bytes - 16) / 16);
        }
    }
    return sum;
}

double TemperatureModel::latestTimeAny() const
{
    double latest = 0;
    QReadLocker locker(&m_lock);
    for (auto it = m_timestamps.begin(); it != m_timestamps.end(); ++it) {
        if (!it.value().isEmpty())
            latest = qMax(latest, it.value().last());
    }
    QReadLocker spillLocker(&m_spillLock);
    for (auto it = m_spillFiles.constBegin(); it != m_spillFiles.constEnd(); ++it) {
        for (const SpillFile &sf : it.value())
            latest = qMax(latest, sf.endTime);
    }
    return latest;
}

SensorReading TemperatureModel::meta(const QString &name) const
{
    QReadLocker locker(&m_lock);
    return m_meta.value(name);
}

void TemperatureModel::setMeta(const QString &name, const SensorReading &meta)
{
    QWriteLocker locker(&m_lock);
    m_meta[name] = meta;
}

double TemperatureModel::minValue(const QString &name) const
{
    double tMin = 0.0, tMax = latestTime(name);
    double cur = 0.0, minV = 0.0, maxV = 0.0, avgV = 0.0;
    windowStats(name, tMin, tMax, cur, minV, maxV, avgV);
    return minV;
}

double TemperatureModel::maxValue(const QString &name) const
{
    double tMin = 0.0, tMax = latestTime(name);
    double cur = 0.0, minV = 0.0, maxV = 0.0, avgV = 0.0;
    windowStats(name, tMin, tMax, cur, minV, maxV, avgV);
    return maxV;
}

double TemperatureModel::avgValue(const QString &name) const
{
    double tMin = 0.0, tMax = latestTime(name);
    double cur = 0.0, minV = 0.0, maxV = 0.0, avgV = 0.0;
    windowStats(name, tMin, tMax, cur, minV, maxV, avgV);
    return avgV;
}

void TemperatureModel::exportCsv(const QString &path, const QStringList &names, const QString &unit) const
{
    QMap<QString, QVector<double>> allTimes, allValues;
    for (const QString &name : names) {
        readRange(name, -1e300, 1e300, allTimes[name], allValues[name]);
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return;
    QTextStream s(&f);
    s << "timestamp(s)";
    for (const QString &name : names)
        s << "," << name << "(" << unit << ")";
    s << "\n";

    QSet<double> timeSet;
    for (const QString &name : names) {
        for (double t : allTimes.value(name)) timeSet.insert(t);
    }
    QList<double> sortedTimes = timeSet.values();
    std::sort(sortedTimes.begin(), sortedTimes.end());

    QMap<QString, int> idx;
    for (const QString &name : names) idx[name] = 0;

    for (double t : sortedTimes) {
        s << QString::number(t, 'f', 3);
        for (const QString &name : names) {
            int &i = idx[name];
            const QVector<double> &ts = allTimes[name];
            const QVector<double> &vs = allValues[name];
            while (i < ts.size() && ts[i] < t) ++i;
            s << ",";
            if (i < ts.size() && qFuzzyCompare(ts[i], t)) {
                s << QString::number(vs[i], 'f', 2);
                ++i;
            }
        }
        s << "\n";
    }

    f.close();
}
