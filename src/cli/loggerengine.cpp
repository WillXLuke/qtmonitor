#include "loggerengine.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTextStream>
#include <QDateTime>
#include <QElapsedTimer>
#include <QSet>
#include <algorithm>
#include <unistd.h>

namespace {
// Approximate per-sample bytes used for cache-budget accounting.
// Two doubles + QVector overhead per entry; we don't need to be exact, just
// consistent so the 8 MB default roughly maps to the number of samples the
// GUI version would log over a similar window.
constexpr size_t kBytesPerSample = 32;
}

LoggerEngine::LoggerEngine(const Options &opt, SensorManager *mgr, QObject *parent)
    : QObject(parent), m_opt(opt), m_mgr(mgr)
{
}

LoggerEngine::~LoggerEngine()
{
    if (m_running) stopAndFlush();
}

bool LoggerEngine::start()
{
    if (m_running) return true;
    if (!m_mgr) {
        emit logMessage(QStringLiteral("logger: no SensorManager provided"));
        return false;
    }

    if (m_opt.sensors.isEmpty())
        m_opt.sensors = m_mgr->sensorNames();

    for (const QString &n : m_opt.sensors) {
        m_series[n] = Series{};
        m_order << n;
    }

    if (!QDir().mkpath(m_opt.outputDir)) {
        emit logMessage(QStringLiteral("error: cannot create output dir %1").arg(m_opt.outputDir));
        return false;
    }
    // Status dir may require root (e.g. /run/mon-cli). Fall back to /tmp if
    // we can't create it — the file is best-effort for Monitor/status display.
    QString statusDir = QFileInfo(m_opt.statusFile).absolutePath();
    if (!QDir().mkpath(statusDir)) {
        const QString fallback = QStringLiteral("/tmp/mon-cli-%1").arg(QString::number(getuid()));
        QDir().mkpath(fallback);
        m_opt.statusFile = fallback + QLatin1Char('/') + QFileInfo(m_opt.statusFile).fileName();
    }

    m_startUtc = QDateTime::currentDateTimeUtc();
    if (m_opt.durationMs > 0)
        m_targetStopUtc = m_startUtc.addMSecs(m_opt.durationMs);

    m_csvPath = m_opt.outputDir + QLatin1Char('/') +
        QStringLiteral("moncli_%1.csv").arg(m_startUtc.toString(QStringLiteral("yyyyMMdd_hhmmss")));

    m_elapsed.start();
    m_running = true;

    connect(&m_sampleTimer, &QTimer::timeout, this, &LoggerEngine::sampleTick);
    m_sampleTimer.start(m_opt.intervalMs);

    connect(&m_statusTimer, &QTimer::timeout, this, &LoggerEngine::writeStatusTick);
    m_statusTimer.start(500);   // 2 Hz status refresh is plenty
    writeStatus();              // initial status

    if (m_opt.durationMs > 0) {
        QTimer::singleShot(m_opt.durationMs, this, [this] {
            emit logMessage(QStringLiteral("logger: duration reached, flushing and exiting"));
            stopAndFlush();
        });
    }

    emit logMessage(QStringLiteral("logger: started; %1 sensor(s), interval %2 ms, output %3")
                    .arg(m_order.size()).arg(m_opt.intervalMs).arg(m_csvPath));
    return true;
}

void LoggerEngine::stopAndFlush()
{
    if (!m_running) return;
    m_running = false;
    m_sampleTimer.stop();
    m_statusTimer.stop();

    if (exportCsv())
        emit logMessage(QStringLiteral("logger: wrote %1").arg(m_csvPath));
    else
        emit logMessage(QStringLiteral("logger: CSV export failed"));

    // Final status update so observers see stopped state with final stats
    writeStatus();
    emit finished();
    // Leave the status file in place: the user asked for min/max/avg to be
    // visible after the logger stops. A subsequent `logger start` overwrites
    // it; `service uninstall` removes the whole /run/mon-cli tree on boot.
}

void LoggerEngine::sampleTick()
{
    const double tSec = m_elapsed.elapsed() / 1000.0;
    const QVector<SensorReading> readings = m_mgr->readTemperatures();

    size_t incoming = 0;
    for (const auto &r : readings) {
        if (!m_series.contains(r.featureName)) continue;
        appendSample(r.featureName, tSec, r.value, r.unit);
        incoming += kBytesPerSample;
    }
    evictOldestIfNeeded(incoming);
}

void LoggerEngine::appendSample(const QString &name, double tSec, double value, const QString &unit)
{
    Series &s = m_series[name];
    s.samples.append({tSec, value});
    s.lastV = value;
    s.unit = unit;
    if (s.count == 0) {
        s.minV = s.maxV = s.sumV = value;
    } else {
        if (value < s.minV) s.minV = value;
        if (value > s.maxV) s.maxV = value;
        s.sumV += value;
    }
    ++s.count;
    m_usedBytes += kBytesPerSample;
}

void LoggerEngine::evictOldestIfNeeded(size_t)
{
    if (m_usedBytes <= m_opt.cacheBytes) return;
    // Drop the oldest 10% of samples from every series. Simple and good
    // enough — the buffer is FIFO across sensors because they all share the
    // same sample tick.
    for (auto &s : m_series) {
        const int drop = s.samples.size() / 10;
        if (drop <= 0) continue;
        s.samples.remove(0, drop);
        m_usedBytes -= static_cast<size_t>(drop) * kBytesPerSample;
    }
}

bool LoggerEngine::exportCsv()
{
    QFile f(m_csvPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;

    QTextStream s(&f);
    s << "timestamp(s)";
    for (const QString &name : m_order) {
        const QString unit = m_series.value(name).unit;
        s << "," << name << "(" << unit << ")";
    }
    if (m_opt.includeStats) {
        for (const QString &name : m_order) {
            s << "," << name << "(avg)"
              << "," << name << "(min)"
              << "," << name << "(max)";
        }
    }
    s << "\n";

    // Merge-sort all sample timestamps across series (same merge strategy
    // as the GUI's exportCsv).
    QSet<double> timeSet;
    for (const QString &name : m_order)
        for (const auto &sm : m_series.value(name).samples)
            timeSet.insert(sm.tSec);
    QList<double> times = timeSet.values();
    std::sort(times.begin(), times.end());

    QMap<QString, int> idx;
    for (const QString &name : m_order) idx[name] = 0;

    for (double t : times) {
        s << QString::number(t, 'f', 3);
        for (const QString &name : m_order) {
            int &i = idx[name];
            const auto &vec = m_series[name].samples;
            while (i < vec.size() && vec[i].tSec < t) ++i;
            s << ",";
            if (i < vec.size() && qAbs(vec[i].tSec - t) < 1e-6) {
                s << QString::number(vec[i].value, 'f', 2);
                ++i;
            }
        }
        if (m_opt.includeStats) {
            for (const QString &name : m_order) {
                const Series &ser = m_series[name];
                const double avg = ser.count > 0 ? ser.sumV / ser.count : 0.0;
                s << "," << QString::number(avg, 'f', 2)
                  << "," << QString::number(ser.minV, 'f', 2)
                  << "," << QString::number(ser.maxV, 'f', 2);
            }
        }
        s << "\n";
    }
    return true;
}

void LoggerEngine::writeStatusTick()
{
    writeStatus();
}

void LoggerEngine::writeStatus()
{
    QJsonObject root;
    root[QStringLiteral("running")]      = m_running;
    root[QStringLiteral("pid")]          = static_cast<qint64>(QCoreApplication::applicationPid());
    root[QStringLiteral("start_utc")]    = m_startUtc.toString(Qt::ISODate);
    root[QStringLiteral("target_stop_utc")] =
        m_targetStopUtc.isValid() ? m_targetStopUtc.toString(Qt::ISODate) : QString();
    root[QStringLiteral("elapsed_ms")]   = static_cast<qint64>(m_elapsed.isValid() ? m_elapsed.elapsed() : 0);
    root[QStringLiteral("csv_path")]     = m_csvPath;
    root[QStringLiteral("output_dir")]   = m_opt.outputDir;
    root[QStringLiteral("include_stats")] = m_opt.includeStats;
    root[QStringLiteral("interval_ms")]  = m_opt.intervalMs;
    root[QStringLiteral("cache_bytes")]  = static_cast<qint64>(m_opt.cacheBytes);

    QJsonObject sensorsObj;
    for (const QString &name : m_order) {
        const Series &s = m_series[name];
        QJsonObject o;
        o[QStringLiteral("last")]  = s.lastV;
        o[QStringLiteral("min")]   = s.minV;
        o[QStringLiteral("max")]   = s.maxV;
        o[QStringLiteral("avg")]   = s.count > 0 ? s.sumV / s.count : 0.0;
        o[QStringLiteral("count")] = static_cast<qint64>(s.count);
        o[QStringLiteral("unit")]  = s.unit;
        sensorsObj[name] = o;
    }
    root[QStringLiteral("sensors")] = sensorsObj;

    QFile f(m_opt.statusFile);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        f.close();
    }
}

void LoggerEngine::removeStatus()
{
    QFile::remove(m_opt.statusFile);
}

bool LoggerEngine::readStatus(const QString &path, QMap<QString, QString> &out)
{
    // Try the canonical path first (root/systemd case), then the per-user
    // fallback used by foreground non-root runs.
    QStringList candidates{path};
    const QString fileName = QFileInfo(path).fileName();
    candidates << QStringLiteral("/tmp/mon-cli-%1/%2")
                      .arg(QString::number(getuid()), fileName);

    QString chosen;
    for (const QString &c : candidates) {
        if (QFile::exists(c)) { chosen = c; break; }
    }
    if (chosen.isEmpty()) return false;

    QFile f(chosen);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;
    const QJsonObject r = doc.object();
    out[QStringLiteral("running")]         = r.value(QStringLiteral("running")).toBool() ? QStringLiteral("yes") : QStringLiteral("no");
    out[QStringLiteral("pid")]             = QString::number(r.value(QStringLiteral("pid")).toInt());
    out[QStringLiteral("start_utc")]       = r.value(QStringLiteral("start_utc")).toString();
    out[QStringLiteral("target_stop_utc")] = r.value(QStringLiteral("target_stop_utc")).toString();
    out[QStringLiteral("elapsed_ms")]      = QString::number(r.value(QStringLiteral("elapsed_ms")).toVariant().toLongLong());
    out[QStringLiteral("csv_path")]        = r.value(QStringLiteral("csv_path")).toString();
    out[QStringLiteral("output_dir")]      = r.value(QStringLiteral("output_dir")).toString();
    out[QStringLiteral("include_stats")]   = r.value(QStringLiteral("include_stats")).toBool() ? QStringLiteral("yes") : QStringLiteral("no");
    out[QStringLiteral("status_path")]     = chosen;
    return true;
}
