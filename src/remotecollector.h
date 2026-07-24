#ifndef REMOTECOLLECTOR_H
#define REMOTECOLLECTOR_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSet>
#include <QMap>
#include <QVector>
#include <QString>
#include <QStringList>
#include "sensormanager.h"

// Receives temperature readings pushed by remote QtMonitor instances over
// TCP/HTTP POST (same JSON shape RemoteSyncManager sends). Filters senders by
// an IP allowlist, groups received samples by remote hostname, and re-emits
// them as SensorReading lists so MainWindow can fold them into the model.
class RemoteCollector : public QObject
{
    Q_OBJECT
public:
    explicit RemoteCollector(QObject *parent = nullptr);

    bool isRunning() const;
    quint16 port() const;
    QString errorString() const;          // last QTcpServer error string
    QString allowlistText() const;      // comma/space separated CIDR or plain IPs
    QString endpointPath() const;       // e.g. "/ingest"

public slots:
    bool start(quint16 port);
    void stop();
    void setAllowlist(const QString &text);   // empty = allow all
    void setEndpointPath(const QString &path);

signals:
    // Emitted once per accepted, parsed batch. readings carries one entry per
    // (remote hostname, sensor) pair, with featureName prefixed by host.
    void readingsReceived(const QString &hostname, const QVector<SensorReading> &readings);
    void statusChanged(const QString &message);

private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    bool ipAllowed(const QHostAddress &addr) const;
    void processHttpRequest(QTcpSocket *sock, const QByteArray &raw);

    QTcpServer *m_server = nullptr;
    QString m_errorString;
    QSet<quint32> m_allowedIpv4;        // exact IPv4 addresses (empty = allow all)
    QList<QPair<quint32,int>> m_allowedCidr; // (network, prefixLen)
    QString m_allowlistText;
    QString m_endpointPath = "/ingest";
    QMap<QTcpSocket*, QByteArray> m_buffers;
};

#endif // REMOTECOLLECTOR_H
