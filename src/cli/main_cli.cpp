// mon-cli: headless CLI companion to the QtMonitor GUI application.
//
// Subcommands:
//   sensors  - one-shot dump of detected temperature sensors
//   watch    - ANSI full-screen live table (simple TUI)
//   collect  - run a RemoteCollector TCP/HTTP server to receive pushed data
//   sync     - push local readings to a remote HTTP endpoint
//
// Built with Qt Core + Qt Network only (no Qt Gui / Widgets), so the resulting
// binary is usable on headless servers without an X/Wayland stack.

#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QTimer>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTextStream>
#include <QHostInfo>
#include <QElapsedTimer>
#include <csignal>
#include <cstdio>
#include <memory>
#include <unistd.h>
#include <sys/ioctl.h>

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>

#include "sensormanager.h"
#include "remotecollector.h"
#include "remotesyncmanager.h"
#include "loggerengine.h"

namespace {

QTextStream& out()   { static QTextStream s(stdout); return s; }
QTextStream& err()   { static QTextStream s(stderr); return s; }

// Ctrl+C inside the event loop -> request a clean quit so destructors run.
void handleSigint(int)
{
    if (QCoreApplication::instance())
        QCoreApplication::instance()->quit();
}

void installSignalHandlers()
{
    struct sigaction sa{};
    sa.sa_handler = handleSigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
}

int termWidth()
{
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0)
        return ws.ws_col;
    return 80;
}

QString formatReading(const SensorReading &r)
{
    return QStringLiteral("%1  %2  %3 %4")
        .arg(r.featureName, -50)
        .arg(r.chipName, -20)
        .arg(r.value, 8, 'f', 2)
        .arg(r.unit);
}

// ---------------------------------------------------------------------------
// Duration parsing for -t/--time: "4h" / "5M" / "6s" (case-insensitive),
// optionally combined (e.g. "1h30m"). Max 48 h. Returns milliseconds, or -1
// on parse error / overflow.
// ---------------------------------------------------------------------------
qint64 parseDurationMs(const QString &text)
{
    if (text.isEmpty()) return -1;
    QRegularExpression re(QStringLiteral("(\\d+)\\s*([hHmMsS])"));
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    qint64 total = 0;
    bool any = false;
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        any = true;
        const qint64 n = m.captured(1).toLongLong();
        const QChar u = m.captured(2).at(0).toLower();
        qint64 factor = 0;
        if (u == QLatin1Char('h')) factor = 3600 * 1000;
        else if (u == QLatin1Char('m')) factor = 60 * 1000;
        else if (u == QLatin1Char('s')) factor = 1000;
        total += n * factor;
    }
    if (!any) return -1;
    const qint64 maxMs = 48LL * 3600 * 1000;
    if (total <= 0 || total > maxMs) return -1;
    return total;
}

// ---------------------------------------------------------------------------
// systemd unit management
// ---------------------------------------------------------------------------
const QString kCollectUnit = QStringLiteral("mon-cli-collect.service");
const QString kSyncUnit    = QStringLiteral("mon-cli-sync.service");
const QString kLoggerUnit  = QStringLiteral("mon-cli-logger.service");
const QString kUnitDir     = QStringLiteral("/etc/systemd/system");
const QString kLoggerStatusPath = QStringLiteral("/run/mon-cli/logger.status");

bool isRootUser() { return geteuid() == 0; }

QString unitPathFor(const QString &name) { return kUnitDir + QLatin1Char('/') + name; }

// Run a systemctl command; returns exit code. stdout/stderr are forwarded.
int runSystemctl(const QStringList &args)
{
    QProcess proc;
    proc.setProcessChannelMode(QProcess::ForwardedChannels);
    proc.start(QStringLiteral("systemctl"), args);
    proc.waitForFinished(-1);
    return proc.exitCode();
}

// Build the ExecStart line for a unit. `binPath` is the mon-cli binary
// location (defaults to /usr/bin/mon-cli in installed systems; we resolve
// the current executable's path so an uninstalled dev build also works).
QString monCliBin()
{
    const QString self = QCoreApplication::applicationFilePath();
    if (QFileInfo(self).isExecutable())
        return self;
    return QStringLiteral("/usr/bin/mon-cli");
}

bool writeUnitFile(const QString &name, const QString &description,
                   const QStringList &execArgs)
{
    const QString path = unitPathFor(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        err() << "error: cannot write " << path << ": " << f.errorString() << '\n';
        err() << "(try running with sudo)\n";
        return false;
    }
    QTextStream ts(&f);
    ts << "[Unit]\n"
       << "Description=" << description << "\n"
       << "After=network.target\n\n"
       << "[Service]\n"
       << "Type=simple\n"
       << "ExecStart=" << monCliBin();
    for (const QString &a : execArgs)
        ts << ' ' << a;
    ts << "\n"
       << "Restart=on-failure\n"
       << "RestartSec=5\n\n"
       << "[Install]\n"
       << "WantedBy=multi-user.target\n";
    ts.flush();
    return true;
}

bool removeUnitFile(const QString &name)
{
    const QString path = unitPathFor(name);
    if (QFile::exists(path) && !QFile::remove(path)) {
        err() << "error: cannot remove " << path << '\n';
        return false;
    }
    return true;
}

bool unitExists(const QString &name)
{
    return QFile::exists(unitPathFor(name));
}

// ---------------------------------------------------------------------------
// service install / uninstall
// ---------------------------------------------------------------------------
int cmdServiceInstall()
{
    if (!isRootUser()) {
        err() << "error: service install must run as root (try sudo mon-cli service install)\n";
        return 2;
    }
    // Write default unit templates; user can later override via
    // `mon-cli collect start --port ...` / `mon-cli sync start --url ...` /
    // `mon-cli logger start ...` which rewrite ExecStart and (re)start.
    if (!writeUnitFile(kCollectUnit,
                       QStringLiteral("mon-cli remote collect server"),
                       {QStringLiteral("collect"), QStringLiteral("--port"), QStringLiteral("8000")}))
        return 2;
    if (!writeUnitFile(kSyncUnit,
                       QStringLiteral("mon-cli remote sync client"),
                       {QStringLiteral("sync"), QStringLiteral("--url"), QStringLiteral("http://127.0.0.1:8000/ingest")}))
        return 2;
    if (!writeUnitFile(kLoggerUnit,
                       QStringLiteral("mon-cli temperature logger"),
                       {QStringLiteral("logger"), QStringLiteral("run"),
                        QStringLiteral("--output-dir"), QStringLiteral("/var/log/mon-cli")}))
        return 2;
    runSystemctl({QStringLiteral("daemon-reload")});
    out() << "installed " << unitPathFor(kCollectUnit) << '\n'
          << "installed " << unitPathFor(kSyncUnit) << '\n'
          << "installed " << unitPathFor(kLoggerUnit) << '\n'
          << "Use `mon-cli collect start [...]` / `mon-cli sync start --url ...` /\n"
          << "    `mon-cli logger start [...]` to enable & start.\n";
    return 0;
}

int cmdServiceUninstall()
{
    if (!isRootUser()) {
        err() << "error: service uninstall must run as root\n";
        return 2;
    }
    for (const QString &n : {kCollectUnit, kSyncUnit, kLoggerUnit}) {
        runSystemctl({QStringLiteral("stop"), n});
        runSystemctl({QStringLiteral("disable"), n});
    }
    bool ok = true;
    ok &= removeUnitFile(kCollectUnit);
    ok &= removeUnitFile(kSyncUnit);
    ok &= removeUnitFile(kLoggerUnit);
    runSystemctl({QStringLiteral("daemon-reload")});
    return ok ? 0 : 2;
}

// ---------------------------------------------------------------------------
// status - show whether each service is installed / enabled / active
// ---------------------------------------------------------------------------
int cmdStatus()
{
    auto showOne = [](const QString &name, const QString &label) {
        out() << label << " (" << name << "):\n";
        if (!unitExists(name)) {
            out() << "  unit:    not installed (run `mon-cli service install`)\n\n";
            return;
        }
        out() << "  unit:    " << unitPathFor(name) << '\n';
        // systemctl is-active returns 0 when active; capture output.
        auto query = [](const QStringList &args) {
            QProcess p;
            p.start(QStringLiteral("systemctl"), args);
            p.waitForFinished(-1);
            return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        };
        const QString active  = query({QStringLiteral("is-active"),  name});
        const QString enabled = query({QStringLiteral("is-enabled"), name});
        out() << "  active:  " << (active.isEmpty()  ? QStringLiteral("unknown") : active)  << '\n';
        out() << "  enabled: " << (enabled.isEmpty() ? QStringLiteral("unknown") : enabled) << '\n';
        out() << '\n';
    };
    showOne(kCollectUnit, QStringLiteral("collect"));
    showOne(kSyncUnit,    QStringLiteral("sync"));
    showOne(kLoggerUnit,  QStringLiteral("logger"));

    // If a logger status file exists, show its live details.
    QMap<QString, QString> ls;
    if (LoggerEngine::readStatus(kLoggerStatusPath, ls)) {
        out() << "logger (status file):\n";
        out() << "  running:      " << ls.value(QStringLiteral("running")) << '\n';
        out() << "  pid:          " << ls.value(QStringLiteral("pid")) << '\n';
        out() << "  started:      " << ls.value(QStringLiteral("start_utc")) << '\n';
        const QString tgt = ls.value(QStringLiteral("target_stop_utc"));
        if (!tgt.isEmpty())
            out() << "  target stop:  " << tgt << '\n';
        const qint64 ms = ls.value(QStringLiteral("elapsed_ms")).toLongLong();
        const qint64 sec = ms / 1000;
        out() << "  elapsed:      "
              << QStringLiteral("%1:%2:%3")
                     .arg(sec / 3600, 2, 10, QLatin1Char('0'))
                     .arg((sec / 60) % 60, 2, 10, QLatin1Char('0'))
                     .arg(sec % 60, 2, 10, QLatin1Char('0')) << '\n';
        out() << "  csv:          " << ls.value(QStringLiteral("csv_path")) << '\n';
        out() << '\n';
    }
    out().flush();
    return 0;
}

// ---------------------------------------------------------------------------
// logs - journalctl for one (or both) services
// ---------------------------------------------------------------------------
int cmdLogs(const QString &which, bool follow, int lines)
{
    QStringList units;
    if (which == QLatin1String("collect") || which.isEmpty())
        units << kCollectUnit;
    if (which == QLatin1String("sync") || which.isEmpty())
        units << kSyncUnit;
    if (which == QLatin1String("logger") || which.isEmpty())
        units << kLoggerUnit;

    QStringList args;
    for (const QString &u : units) { args << QStringLiteral("-u") << u; }
    args << QStringLiteral("-n") << QString::number(lines) << QStringLiteral("--no-pager");
    if (follow) args << QStringLiteral("-f");

    QProcess proc;
    proc.setProcessChannelMode(QProcess::ForwardedChannels);
    proc.start(QStringLiteral("journalctl"), args);
    proc.waitForFinished(-1);
    return proc.exitCode();
}

QJsonObject readingToJson(const SensorReading &r)
{
    QJsonObject o;
    o[QStringLiteral("sensor")] = r.featureName;
    o[QStringLiteral("chip")]   = r.chipName;
    o[QStringLiteral("label")]  = r.label;
    o[QStringLiteral("value")]  = r.value;
    o[QStringLiteral("unit")]   = r.unit;
    o[QStringLiteral("valid")]  = r.valid;
    return o;
}

// ---------------------------------------------------------------------------
// sensors
// ---------------------------------------------------------------------------
int cmdSensors(SensorManager &mgr, const QCommandLineParser &p)
{
    const bool json = p.isSet(QStringLiteral("json"));
    const QVector<SensorReading> readings = mgr.readTemperatures();
    const QString tsLocal = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));

    if (json) {
        QJsonArray arr;
        for (const auto &r : readings) arr.append(readingToJson(r));
        QJsonObject root;
        root[QStringLiteral("hostname")] = QHostInfo::localHostName();
        root[QStringLiteral("timestamp")] = QDateTime::currentDateTime().toString(Qt::ISODate);
        root[QStringLiteral("data")] = arr;
        out() << QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)) << '\n';
        return 0;
    }

    out() << "time: " << tsLocal << "\n";
    out() << QStringLiteral("%1  %2  %3\n")
                 .arg(QStringLiteral("SENSOR"), -50)
                 .arg(QStringLiteral("CHIP"), -20)
                 .arg(QStringLiteral("VALUE"));
    for (const auto &r : readings)
        out() << formatReading(r) << '\n';
    out().flush();
    return 0;
}

// ---------------------------------------------------------------------------
// Monitor - simple ANSI-redraw live table (default view, 100 ms refresh)
// ---------------------------------------------------------------------------
int cmdTable(SensorManager &mgr, QCoreApplication &app, int intervalMs = 100)
{
    if (intervalMs < 20) intervalMs = 20;

    // Hide cursor, alternate screen
    out() << "\033[?1049h\033[?25l";
    out().flush();

    auto restore = [] {
        out() << "\033[?25h\033[?1049l";
        out().flush();
    };

    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, restore);

    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&mgr] {
        const QVector<SensorReading> readings = mgr.readTemperatures();
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const int width = termWidth();

        // Move cursor home, clear screen
        out() << "\033[H\033[2J";
        out() << "Monitor  -  " << ts
              << "   host: " << QHostInfo::localHostName()
              << "   (Ctrl+C to quit)\n";
        out() << QString(width, '-') << "\n";

        // Logger status block (if a logger status file exists).
        {
            // Resolve the actual status path (handles /run vs /tmp fallback).
            QString statusPath;
            {
                QMap<QString, QString> probe;
                if (LoggerEngine::readStatus(kLoggerStatusPath, probe))
                    statusPath = probe.value(QStringLiteral("status_path"));
            }
            if (!statusPath.isEmpty()) {
                QFile f(statusPath);
                if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                    if (doc.isObject()) {
                        const QJsonObject r = doc.object();
                        const bool running = r.value(QStringLiteral("running")).toBool();
                        const qint64 elapsedMs = r.value(QStringLiteral("elapsed_ms")).toVariant().toLongLong();
                        const QString startUtc = r.value(QStringLiteral("start_utc")).toString();
                        const QString targetUtc = r.value(QStringLiteral("target_stop_utc")).toString();
                        const QString csvPath = r.value(QStringLiteral("csv_path")).toString();

                        const qint64 sec = elapsedMs / 1000;
                        const QString elapsedStr = QStringLiteral("%1:%2:%3")
                            .arg(sec / 3600, 2, 10, QLatin1Char('0'))
                            .arg((sec / 60) % 60, 2, 10, QLatin1Char('0'))
                            .arg(sec % 60, 2, 10, QLatin1Char('0'));

                        out() << "Logger: " << (running ? QStringLiteral("RUNNING") : QStringLiteral("STOPPED"))
                              << "   elapsed: " << elapsedStr
                              << "   started: " << (startUtc.isEmpty() ? QStringLiteral("-") : startUtc)
                              << "\n";
                        if (!targetUtc.isEmpty())
                            out() << "        target stop: " << targetUtc << "\n";
                        if (!csvPath.isEmpty())
                            out() << "        csv: " << csvPath << "\n";

                        // Per-sensor min/max/avg from the logger's status file.
                        const QJsonObject sensors = r.value(QStringLiteral("sensors")).toObject();
                        if (!sensors.isEmpty()) {
                            out() << QStringLiteral("        %1  %2  %3  %4\n")
                                .arg(QStringLiteral("SENSOR"), -40)
                                .arg(QStringLiteral("MIN"), 8)
                                .arg(QStringLiteral("AVG"), 8)
                                .arg(QStringLiteral("MAX"), 8);
                            for (auto it = sensors.begin(); it != sensors.end(); ++it) {
                                const QJsonObject o = it.value().toObject();
                                out() << QStringLiteral("        %1  %2  %3  %4 %5\n")
                                    .arg(it.key(), -40)
                                    .arg(o.value(QStringLiteral("min")).toDouble(), 8, 'f', 2)
                                    .arg(o.value(QStringLiteral("avg")).toDouble(), 8, 'f', 2)
                                    .arg(o.value(QStringLiteral("max")).toDouble(), 8, 'f', 2)
                                    .arg(o.value(QStringLiteral("unit")).toString());
                            }
                        }
                        out() << QString(width, '-') << "\n";
                    }
                }
            }
        }

        out() << QStringLiteral("%1  %2  %3\n")
                     .arg(QStringLiteral("SENSOR"), -50)
                     .arg(QStringLiteral("CHIP"), -20)
                     .arg(QStringLiteral("VALUE"));
        out() << QString(width, '-') << "\n";
        for (const auto &r : readings)
            out() << formatReading(r) << '\n';
        out().flush();
    });
    timer.start(intervalMs);

    const int rc = app.exec();
    restore();
    return rc;
}

// ---------------------------------------------------------------------------
// collect - run RemoteCollector server and dump received readings (foreground)
// ---------------------------------------------------------------------------
int cmdCollect(const QCommandLineParser &p, QCoreApplication &app)
{
    bool ok = false;
    quint16 port = static_cast<quint16>(p.value(QStringLiteral("port")).toUInt(&ok));
    if (!ok || port == 0) port = 8000;

    // Validate -t/--time before doing anything else.
    qint64 timeLimitMs = -1;
    if (p.isSet(QStringLiteral("time"))) {
        timeLimitMs = parseDurationMs(p.value(QStringLiteral("time")));
        if (timeLimitMs < 0) {
            err() << "collect: invalid -t/--time value (use e.g. 4h, 5M, 6s; max 48h)\n";
            return 2;
        }
    }

    RemoteCollector collector;
    if (p.isSet(QStringLiteral("path")))
        collector.setEndpointPath(p.value(QStringLiteral("path")));
    if (p.isSet(QStringLiteral("allow")))
        collector.setAllowlist(p.value(QStringLiteral("allow")));

    QObject::connect(&collector, &RemoteCollector::statusChanged, &app,
        [](const QString &msg) {
            err() << "[collect] " << msg << '\n';
            err().flush();
        });

    QObject::connect(&collector, &RemoteCollector::readingsReceived, &app,
        [](const QString &host, const QVector<SensorReading> &readings) {
            const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
            out() << "[" << ts << "] from " << host << ":\n";
            for (const auto &r : readings)
                out() << "  " << formatReading(r) << '\n';
            out().flush();
        });

    if (!collector.start(port)) {
        err() << "collect: listen failed: " << collector.errorString() << '\n';
        return 2;
    }

    err() << "mon-cli collect listening on :" << port
          << collector.endpointPath() << "  (Ctrl+C to stop)\n";
    if (timeLimitMs > 0) {
        err() << "mon-cli collect will exit after "
              << p.value(QStringLiteral("time")) << '\n';
    }
    err().flush();

    if (timeLimitMs > 0) {
        QTimer::singleShot(timeLimitMs, &app, [&app] {
            err() << "mon-cli collect: time limit reached, exiting\n";
            app.quit();
        });
    }

    return app.exec();
}

// ---------------------------------------------------------------------------
// sync - push local readings to a remote HTTP endpoint (foreground)
// ---------------------------------------------------------------------------
int cmdSync(SensorManager &mgr, const QCommandLineParser &p, QCoreApplication &app)
{
    const QString url = p.value(QStringLiteral("url"));
    if (url.isEmpty()) {
        err() << "sync: --url is required\n";
        return 2;
    }

    // Validate -t/--time before doing anything else.
    qint64 timeLimitMs = -1;
    if (p.isSet(QStringLiteral("time"))) {
        timeLimitMs = parseDurationMs(p.value(QStringLiteral("time")));
        if (timeLimitMs < 0) {
            err() << "sync: invalid -t/--time value (use e.g. 4h, 5M, 6s; max 48h)\n";
            return 2;
        }
    }

    bool ok = false;
    int intervalMs = p.value(QStringLiteral("interval")).toInt(&ok);
    if (!ok || intervalMs < 100) intervalMs = 1000;

    QStringList selected;
    if (p.isSet(QStringLiteral("sensors"))) {
        const QString raw = p.value(QStringLiteral("sensors"));
        for (const QString &s : raw.split(QLatin1Char(','), Qt::SkipEmptyParts))
            selected << s.trimmed();
    } else {
        selected = mgr.sensorNames();
    }

    RemoteSyncManager sync;
    sync.setEnabled(true);
    sync.setUrl(url);
    sync.setIntervalMs(intervalMs);
    sync.setSelectedSensors(selected);

    QObject::connect(&sync, &RemoteSyncManager::sendFinished, &app,
        [](bool okFlag, const QString &msg) {
            if (!okFlag)
                err() << "[sync] send failed: " << msg << '\n';
        });

    const QString hostname = QHostInfo::localHostName();
    QElapsedTimer elapsed;
    elapsed.start();

    err() << "mon-cli sync pushing " << selected.size()
          << " sensor(s) to " << url << " every " << intervalMs << " ms\n";
    if (timeLimitMs > 0) {
        err() << "mon-cli sync will exit after "
              << p.value(QStringLiteral("time")) << '\n';
    }
    err().flush();

    if (timeLimitMs > 0) {
        QTimer::singleShot(timeLimitMs, &app, [&app] {
            err() << "mon-cli sync: time limit reached, exiting\n";
            app.quit();
        });
    }

    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        const QVector<SensorReading> readings = mgr.readTemperatures();
        sync.maybeSend(readings, elapsed.elapsed() / 1000.0, hostname, QStringLiteral("°C"));
    });
    timer.start(intervalMs);

    return app.exec();
}

// ---------------------------------------------------------------------------
// logger - foreground engine entry (this is what the systemd unit runs)
// ---------------------------------------------------------------------------
int cmdLoggerRun(SensorManager &mgr, const QCommandLineParser &p, QCoreApplication &app)
{
    LoggerEngine::Options opt;
    opt.outputDir     = p.value(QStringLiteral("output-dir"));
    opt.statusFile    = kLoggerStatusPath;
    opt.intervalMs    = p.value(QStringLiteral("interval")).toInt();
    opt.includeStats  = p.isSet(QStringLiteral("stats"));
    if (opt.intervalMs < 20) opt.intervalMs = 100;

    if (p.isSet(QStringLiteral("cache-mb"))) {
        bool ok = false;
        const qint64 mb = p.value(QStringLiteral("cache-mb")).toLongLong(&ok);
        if (ok && mb > 0) opt.cacheBytes = static_cast<size_t>(mb) * 1024 * 1024;
    }
    if (p.isSet(QStringLiteral("sensors"))) {
        const QString raw = p.value(QStringLiteral("sensors"));
        for (const QString &s : raw.split(QLatin1Char(','), Qt::SkipEmptyParts))
            opt.sensors << s.trimmed();
    }
    if (p.isSet(QStringLiteral("time"))) {
        opt.durationMs = parseDurationMs(p.value(QStringLiteral("time")));
        if (opt.durationMs < 0) {
            err() << "logger: invalid -t/--time value (use e.g. 4h, 5M, 6s; max 48h)\n";
            return 2;
        }
    }

    LoggerEngine engine(opt, &mgr);
    QObject::connect(&engine, &LoggerEngine::logMessage, &app,
        [](const QString &line) {
            err() << line << '\n';
            err().flush();
        });
    // When the engine finishes (planned duration reached), quit the app.
    // SIGTERM/SIGINT also quit via the signal handler installed in main().
    QObject::connect(&engine, &LoggerEngine::finished, &app, &QCoreApplication::quit);

    if (!engine.start())
        return 2;

    // Wrap: after the event loop returns (duration reached or SIGTERM/SIGINT),
    // make sure the CSV is flushed.
    const int rc = app.exec();
    engine.stopAndFlush();
    return rc;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("mon-cli"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.0.3"));

    installSignalHandlers();

    // First positional arg is the subcommand; the rest of parsing is done
    // per-subcommand so each can have its own option set.
    QCommandLineParser global;
    global.setApplicationDescription(QStringLiteral(
        "mon-cli - headless temperature monitor (companion to qtmonitor).\n\n"
        "Run with no arguments to pick a mode from a menu.\n\n"
        "Subcommands (foreground):\n"
        "  monitor          open the Monitor live table directly\n"
        "  sensors          one-shot dump of detected temperatures (with time)\n"
        "  collect          listen for pushed data (foreground; -t 4h to auto-exit)\n"
        "  sync             push local readings (foreground;    -t 4h to auto-exit)\n\n"
        "Background services (systemd):\n"
        "  service install  write mon-cli-{collect,sync,logger}.service unit files\n"
        "  service uninstall  stop, disable and remove the unit files\n"
        "  collect start [opts]   rewrite collect unit with opts, then start\n"
        "  collect stop           stop the collect service\n"
        "  sync start --url ...   rewrite sync unit with opts, then start\n"
        "  sync stop              stop the sync service\n"
        "  logger start [opts]    rewrite logger unit, start recording to CSV\n"
        "  logger stop            stop the logger (flushes CSV)\n"
        "  logger status          show logger service + live status\n"
        "  logger logs            journalctl for the logger service\n"
        "  status                 show collect/sync/logger service state\n"
        "  logs [collect|sync|logger] [-f] [-n N]   journalctl for services\n"));
    global.addHelpOption();
    global.addVersionOption();
    global.addPositionalArgument(QStringLiteral("command"),
                                 QStringLiteral("subcommand to run"));
    global.addPositionalArgument(QStringLiteral("args"),
                                 QStringLiteral("subcommand arguments"),
                                 QStringLiteral("[args...]"));
    // Treat everything after the first positional as positional, so each
    // subcommand's own parser sees its --options untouched.
    global.setOptionsAfterPositionalArgumentsMode(
        QCommandLineParser::ParseAsPositionalArguments);
    global.process(app);

    const QStringList pos = global.positionalArguments();

    SensorManager mgr;
    if (!mgr.initialize())
        err() << "warning: lm-sensors unavailable; using dummy data\n";

    // No subcommand -> interactive menu: pick the live table or help.
    if (pos.isEmpty()) {
        if (!isatty(STDIN_FILENO)) {
            // Not interactive: fall back to help so scripts don't hang.
            global.showHelp(0);
        }
        out() << "mon-cli - pick a mode:\n"
              << "  1) Monitor\n"
              << "  2) help\n"
              << "choice [1/2]: ";
        out().flush();
        QTextStream in(stdin);
        const QString choice = in.readLine().trimmed();
        if (choice == QLatin1String("2")) {
            global.showHelp(0);
        }
        // Default: enter the live table.
        return cmdTable(mgr, app);
    }

    const QString cmd = pos.first();
    const QStringList rest = pos.mid(1);

    // Helper: build a parser for a subcommand, with shared options.
    auto makeParser = [&](const QString &desc) {
        auto p = std::make_unique<QCommandLineParser>();
        p->setApplicationDescription(desc);
        p->addHelpOption();
        return p;
    };
    auto processSub = [&](QCommandLineParser &p, const QString &name,
                          const QStringList &extraArgs = QStringList()) {
        QStringList args;
        args << QStringLiteral("mon-cli ") + name;
        const QStringList sub = extraArgs.isEmpty() ? rest : extraArgs;
        args << sub;
        p.process(args);
    };

    if (cmd == QLatin1String("sensors")) {
        auto p = makeParser(QStringLiteral("One-shot dump of detected temperatures."));
        p->addOption({QStringLiteral("json"), QStringLiteral("Output JSON instead of a table.")});
        processSub(*p, cmd);
        return cmdSensors(mgr, *p);
    }

    // ------------------------------------------------------------------
    // monitor: open the Monitor live table directly (same as menu choice 1)
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("monitor")) {
        auto p = makeParser(QStringLiteral("Open the Monitor live table."));
        p->addOption({QStringLiteral("interval"),
                     QStringLiteral("Refresh interval in ms (default 100)."),
                     QStringLiteral("ms"), QStringLiteral("100")});
        processSub(*p, cmd);
        bool ok = false;
        const int iv = p->value(QStringLiteral("interval")).toInt(&ok);
        return cmdTable(mgr, app, (ok && iv > 0) ? iv : 100);
    }

    // ------------------------------------------------------------------
    // logger: start/stop/status/logs
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("logger")) {
        const QString action = rest.isEmpty() ? QString() : rest.first();
        const QStringList actionArgs = rest.isEmpty() ? QStringList() : rest.mid(1);

        if (action == QLatin1String("start")) {
            auto p = makeParser(QStringLiteral(
                "Rewrite the logger unit with the given options and start the service.\n"
                "The logger samples sensors into an in-memory cache and writes a CSV\n"
                "to the output directory when stopped or when -t expires."));
            p->addOption({QStringLiteral("output-dir"),
                         QStringLiteral("Directory for the CSV file (default /var/log/mon-cli)."),
                         QStringLiteral("dir"), QStringLiteral("/var/log/mon-cli")});
            p->addOption({QStringLiteral("interval"),
                         QStringLiteral("Sample interval ms (default 100)."),
                         QStringLiteral("ms"), QStringLiteral("100")});
            p->addOption({QStringLiteral("cache-mb"),
                         QStringLiteral("In-memory cache size in MB (default 8)."),
                         QStringLiteral("mb"), QStringLiteral("8")});
            p->addOption({QStringLiteral("stats"),
                         QStringLiteral("Include avg/min/max columns in the CSV.")});
            p->addOption({QStringLiteral("sensors"),
                         QStringLiteral("Comma-separated sensor names; default = all."),
                         QStringLiteral("list")});
            p->addOption({{QStringLiteral("t"), QStringLiteral("time")},
                         QStringLiteral("Stop and flush CSV after this duration (e.g. 4h / 5M / 6s; max 48h)."),
                         QStringLiteral("duration")});
            processSub(*p, QStringLiteral("logger start"), actionArgs);
            if (!isRootUser()) { err() << "error: logger start must run as root\n"; return 2; }

            QStringList exec{QStringLiteral("logger"), QStringLiteral("run"),
                             QStringLiteral("--output-dir"), p->value(QStringLiteral("output-dir")),
                             QStringLiteral("--interval"),   p->value(QStringLiteral("interval")),
                             QStringLiteral("--cache-mb"),    p->value(QStringLiteral("cache-mb"))};
            if (p->isSet(QStringLiteral("stats")))
                exec << QStringLiteral("--stats");
            if (p->isSet(QStringLiteral("sensors")))
                exec << QStringLiteral("--sensors") << p->value(QStringLiteral("sensors"));
            if (p->isSet(QStringLiteral("time"))) {
                const qint64 ms = parseDurationMs(p->value(QStringLiteral("time")));
                if (ms < 0) {
                    err() << "error: invalid -t/--time value (max 48h)\n";
                    return 2;
                }
                exec << QStringLiteral("--time") << p->value(QStringLiteral("time"));
            }

            if (!writeUnitFile(kLoggerUnit,
                               QStringLiteral("mon-cli temperature logger"), exec))
                return 2;
            runSystemctl({QStringLiteral("daemon-reload")});
            runSystemctl({QStringLiteral("enable"), kLoggerUnit});
            return runSystemctl({QStringLiteral("restart"), kLoggerUnit});
        }
        if (action == QLatin1String("stop")) {
            if (!isRootUser()) { err() << "error: logger stop must run as root\n"; return 2; }
            return runSystemctl({QStringLiteral("stop"), kLoggerUnit});
        }
        if (action == QLatin1String("status")) {
            runSystemctl({QStringLiteral("status"), kLoggerUnit, QStringLiteral("--no-pager")});
            QMap<QString, QString> ls;
            if (LoggerEngine::readStatus(kLoggerStatusPath, ls)) {
                out() << "\nlogger live status:\n";
                out() << "  running:      " << ls.value(QStringLiteral("running")) << '\n';
                out() << "  pid:          " << ls.value(QStringLiteral("pid")) << '\n';
                out() << "  started:      " << ls.value(QStringLiteral("start_utc")) << '\n';
                const QString tgt = ls.value(QStringLiteral("target_stop_utc"));
                if (!tgt.isEmpty())
                    out() << "  target stop:  " << tgt << '\n';
                const qint64 ms = ls.value(QStringLiteral("elapsed_ms")).toLongLong();
                const qint64 sec = ms / 1000;
                out() << "  elapsed:      "
                      << QStringLiteral("%1:%2:%3")
                             .arg(sec / 3600, 2, 10, QLatin1Char('0'))
                             .arg((sec / 60) % 60, 2, 10, QLatin1Char('0'))
                             .arg(sec % 60, 2, 10, QLatin1Char('0')) << '\n';
                out() << "  csv:          " << ls.value(QStringLiteral("csv_path")) << '\n';
                out().flush();
            }
            return 0;
        }
        if (action == QLatin1String("logs")) {
            return cmdLogs(QStringLiteral("logger"), false, 100);
        }
        if (action == QLatin1String("run")) {
            // Internal: this is what the systemd unit executes. Not shown in help.
            auto p = makeParser(QStringLiteral("Run the logger engine in the foreground."));
            p->addOption({QStringLiteral("output-dir"), QStringLiteral("CSV output dir."), QStringLiteral("dir"), QStringLiteral("/var/log/mon-cli")});
            p->addOption({QStringLiteral("interval"),   QStringLiteral("Sample interval ms."), QStringLiteral("ms"), QStringLiteral("100")});
            p->addOption({QStringLiteral("cache-mb"),   QStringLiteral("Cache MB."), QStringLiteral("mb"), QStringLiteral("8")});
            p->addOption({QStringLiteral("stats"),      QStringLiteral("Include avg/min/max columns.")});
            p->addOption({QStringLiteral("sensors"),    QStringLiteral("Comma-separated sensors."), QStringLiteral("list")});
            p->addOption({{QStringLiteral("t"), QStringLiteral("time")}, QStringLiteral("Auto-stop after duration."), QStringLiteral("duration")});
            processSub(*p, QStringLiteral("logger run"), actionArgs);
            return cmdLoggerRun(mgr, *p, app);
        }

        err() << "logger: unknown action (use start | stop | status | logs)\n";
        return 2;
    }

    // ------------------------------------------------------------------
    // collect: foreground OR start/stop/status/logs
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("collect")) {
        const QString action = rest.isEmpty() ? QString() : rest.first();
        const QStringList actionArgs = rest.isEmpty() ? QStringList() : rest.mid(1);

        if (action == QLatin1String("start")) {
            auto p = makeParser(QStringLiteral("Rewrite the collect unit and start the service."));
            p->addOption({QStringLiteral("port"), QStringLiteral("Listen port (default 8000)."), QStringLiteral("port"), QStringLiteral("8000")});
            p->addOption({QStringLiteral("path"), QStringLiteral("HTTP endpoint path."), QStringLiteral("path"), QStringLiteral("/ingest")});
            p->addOption({QStringLiteral("allow"), QStringLiteral("Comma/space IP/CIDR allowlist."), QStringLiteral("list")});
            processSub(*p, QStringLiteral("collect start"), actionArgs);
            if (!isRootUser()) { err() << "error: collect start must run as root\n"; return 2; }
            QStringList exec{QStringLiteral("collect"),
                             QStringLiteral("--port"), p->value(QStringLiteral("port")),
                             QStringLiteral("--path"), p->value(QStringLiteral("path"))};
            if (p->isSet(QStringLiteral("allow")))
                exec << QStringLiteral("--allow") << p->value(QStringLiteral("allow"));
            if (!writeUnitFile(kCollectUnit,
                               QStringLiteral("mon-cli remote collect server"), exec))
                return 2;
            runSystemctl({QStringLiteral("daemon-reload")});
            runSystemctl({QStringLiteral("enable"), kCollectUnit});
            return runSystemctl({QStringLiteral("restart"), kCollectUnit});
        }
        if (action == QLatin1String("stop")) {
            if (!isRootUser()) { err() << "error: collect stop must run as root\n"; return 2; }
            return runSystemctl({QStringLiteral("stop"), kCollectUnit});
        }
        if (action == QLatin1String("status")) {
            return runSystemctl({QStringLiteral("status"), kCollectUnit, QStringLiteral("--no-pager")});
        }
        if (action == QLatin1String("logs")) {
            return cmdLogs(QStringLiteral("collect"), false, 100);
        }

        // Foreground: no action, just options.
        auto p = makeParser(QStringLiteral("Run a remote-collection server (foreground)."));
        p->addOption({QStringLiteral("port"), QStringLiteral("TCP port to listen on (default 8000)."), QStringLiteral("port"), QStringLiteral("8000")});
        p->addOption({QStringLiteral("path"), QStringLiteral("HTTP endpoint path (default /ingest)."), QStringLiteral("path"), QStringLiteral("/ingest")});
        p->addOption({QStringLiteral("allow"), QStringLiteral("Comma/space-separated IP or CIDR allowlist; empty = allow all."), QStringLiteral("list")});
        p->addOption({{QStringLiteral("t"), QStringLiteral("time")},
                     QStringLiteral("Auto-exit after this duration, e.g. 4h / 5M / 6s (max 48h)."),
                     QStringLiteral("duration")});
        processSub(*p, cmd);
        return cmdCollect(*p, app);
    }

    // ------------------------------------------------------------------
    // sync: foreground OR start/stop/status/logs
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("sync")) {
        const QString action = rest.isEmpty() ? QString() : rest.first();
        const QStringList actionArgs = rest.isEmpty() ? QStringList() : rest.mid(1);

        if (action == QLatin1String("start")) {
            auto p = makeParser(QStringLiteral("Rewrite the sync unit and start the service."));
            p->addOption({QStringLiteral("url"), QStringLiteral("Destination URL (required)."), QStringLiteral("url")});
            p->addOption({QStringLiteral("interval"), QStringLiteral("Send interval ms (default 1000)."), QStringLiteral("ms"), QStringLiteral("1000")});
            p->addOption({QStringLiteral("sensors"), QStringLiteral("Comma-separated sensor names."), QStringLiteral("list")});
            processSub(*p, QStringLiteral("sync start"), actionArgs);
            if (p->value(QStringLiteral("url")).isEmpty()) {
                err() << "error: sync start requires --url\n";
                return 2;
            }
            if (!isRootUser()) { err() << "error: sync start must run as root\n"; return 2; }
            QStringList exec{QStringLiteral("sync"),
                             QStringLiteral("--url"), p->value(QStringLiteral("url")),
                             QStringLiteral("--interval"), p->value(QStringLiteral("interval"))};
            if (p->isSet(QStringLiteral("sensors")))
                exec << QStringLiteral("--sensors") << p->value(QStringLiteral("sensors"));
            if (!writeUnitFile(kSyncUnit,
                               QStringLiteral("mon-cli remote sync client"), exec))
                return 2;
            runSystemctl({QStringLiteral("daemon-reload")});
            runSystemctl({QStringLiteral("enable"), kSyncUnit});
            return runSystemctl({QStringLiteral("restart"), kSyncUnit});
        }
        if (action == QLatin1String("stop")) {
            if (!isRootUser()) { err() << "error: sync stop must run as root\n"; return 2; }
            return runSystemctl({QStringLiteral("stop"), kSyncUnit});
        }
        if (action == QLatin1String("status")) {
            return runSystemctl({QStringLiteral("status"), kSyncUnit, QStringLiteral("--no-pager")});
        }
        if (action == QLatin1String("logs")) {
            return cmdLogs(QStringLiteral("sync"), false, 100);
        }

        auto p = makeParser(QStringLiteral("Push local readings to a remote endpoint (foreground)."));
        p->addOption({QStringLiteral("url"), QStringLiteral("Destination URL (e.g. http://host:8000/ingest). Required."), QStringLiteral("url")});
        p->addOption({QStringLiteral("interval"), QStringLiteral("Send interval in milliseconds (default 1000)."), QStringLiteral("ms"), QStringLiteral("1000")});
        p->addOption({QStringLiteral("sensors"), QStringLiteral("Comma-separated sensor names to send; default = all detected."), QStringLiteral("list")});
        p->addOption({{QStringLiteral("t"), QStringLiteral("time")},
                     QStringLiteral("Auto-exit after this duration, e.g. 4h / 5M / 6s (max 48h)."),
                     QStringLiteral("duration")});
        processSub(*p, cmd);
        return cmdSync(mgr, *p, app);
    }

    // ------------------------------------------------------------------
    // service install / uninstall
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("service")) {
        const QString action = rest.isEmpty() ? QString() : rest.first();
        if (action == QLatin1String("install"))   return cmdServiceInstall();
        if (action == QLatin1String("uninstall")) return cmdServiceUninstall();
        err() << "service: unknown action (use install | uninstall)\n";
        return 2;
    }

    // ------------------------------------------------------------------
    // status / logs (top-level)
    // ------------------------------------------------------------------
    if (cmd == QLatin1String("status")) return cmdStatus();

    if (cmd == QLatin1String("logs")) {
        auto p = makeParser(QStringLiteral("Show journalctl logs for mon-cli services."));
        p->addOption({{QStringLiteral("f"), QStringLiteral("follow")},
                     QStringLiteral("Follow log output (like journalctl -f).")});
        p->addOption({{QStringLiteral("n"), QStringLiteral("lines")},
                     QStringLiteral("Number of lines to show (default 100)."),
                     QStringLiteral("n"), QStringLiteral("100")});
        p->addPositionalArgument(QStringLiteral("service"),
                                 QStringLiteral("collect | sync | logger | (empty for all)"),
                                 QStringLiteral("[service]"));
        processSub(*p, cmd);
        const QStringList args = p->positionalArguments();
        const QString which = args.isEmpty() ? QString() : args.first();
        bool ok = false;
        const int lines = p->value(QStringLiteral("lines")).toInt(&ok);
        return cmdLogs(which, p->isSet(QStringLiteral("follow")),
                       (ok && lines > 0) ? lines : 100);
    }

    err() << "unknown subcommand: " << cmd << "\n\n";
    global.showHelp(2);
}
