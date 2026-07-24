#ifndef REMOTESYNCMANAGER_H
#define REMOTESYNCMANAGER_H

#include <QObject>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVector>
#include "sensormanager.h"

class RemoteSyncManager : public QObject
{
    Q_OBJECT
public:
    explicit RemoteSyncManager(QObject *parent = nullptr);

    bool isEnabled() const;
    void setEnabled(bool enabled);
    QString url() const;
    void setUrl(const QString &url);
    int intervalMs() const;
    void setIntervalMs(int ms);
    QStringList selectedSensors() const;
    void setSelectedSensors(const QStringList &sensors);

    void maybeSend(const QVector<SensorReading> &readings, double elapsedSec, const QString &hostname, const QString &unit = QStringLiteral("°C"));

signals:
    void sendFinished(bool success, const QString &message);

private slots:
    void onReplyFinished(QNetworkReply *reply);

private:
    QTimer *m_timer = nullptr;
    QNetworkAccessManager *m_manager = nullptr;
    bool m_enabled = false;
    QString m_url;
    int m_intervalMs = 1000;
    QStringList m_selectedSensors;
    QMap<QString, SensorReading> m_lastReadings;
};

#endif // REMOTESYNCMANAGER_H
