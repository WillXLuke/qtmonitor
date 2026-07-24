#include "remotesyncmanager.h"
#include <QUrl>
#include <QHostInfo>

RemoteSyncManager::RemoteSyncManager(QObject *parent)
    : QObject(parent)
{
    m_manager = new QNetworkAccessManager(this);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        // Trigger send; will be called from maybeSend each update tick
    });
}

bool RemoteSyncManager::isEnabled() const { return m_enabled; }
void RemoteSyncManager::setEnabled(bool enabled) { m_enabled = enabled; }
QString RemoteSyncManager::url() const { return m_url; }
void RemoteSyncManager::setUrl(const QString &url) { m_url = url; }
int RemoteSyncManager::intervalMs() const { return m_intervalMs; }
void RemoteSyncManager::setIntervalMs(int ms) { m_intervalMs = ms; }
QStringList RemoteSyncManager::selectedSensors() const { return m_selectedSensors; }
void RemoteSyncManager::setSelectedSensors(const QStringList &sensors) { m_selectedSensors = sensors; }

void RemoteSyncManager::maybeSend(const QVector<SensorReading> &readings, double elapsedSec, const QString &hostname, const QString &unit)
{
    if (!m_enabled || m_url.isEmpty())
        return;

    for (const SensorReading &r : readings)
        m_lastReadings[r.featureName] = r;

    if (m_timer->isActive())
        return;

    QJsonArray arr;
    for (const QString &name : m_selectedSensors) {
        if (!m_lastReadings.contains(name))
            continue;
        const SensorReading &r = m_lastReadings[name];
        QJsonObject obj;
        obj["sensor"] = name;
        obj["value"] = r.value;
        // Always report the value in the unit the user has currently selected
        // (°C or °F). The sender already converted to the chosen unit so the
        // number is correct; the unit field tells the receiver which system
        // the number is in.
        obj["unit"] = unit;
        obj["time"] = elapsedSec;
        obj["hostname"] = hostname;
        arr.append(obj);
    }

    QJsonObject root;
    root["timestamp"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["hostname"] = hostname;
    root["interval_ms"] = m_intervalMs;
    root["data"] = arr;

    QNetworkRequest req{QUrl(m_url)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = m_manager->post(req, QJsonDocument(root).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onReplyFinished(reply);
    });

    m_timer->start(m_intervalMs);
}

void RemoteSyncManager::onReplyFinished(QNetworkReply *reply)
{
    bool ok = (reply->error() == QNetworkReply::NoError);
    emit sendFinished(ok, ok ? "OK" : reply->errorString());
    reply->deleteLater();
}
