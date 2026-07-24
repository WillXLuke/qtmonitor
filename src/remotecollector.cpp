#include "remotecollector.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QDebug>

RemoteCollector::RemoteCollector(QObject *parent)
    : QObject(parent)
{
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &RemoteCollector::onNewConnection);
}

bool RemoteCollector::isRunning() const { return m_server->isListening(); }
quint16 RemoteCollector::port() const { return m_server->serverPort(); }
QString RemoteCollector::errorString() const { return m_errorString; }
QString RemoteCollector::allowlistText() const { return m_allowlistText; }
QString RemoteCollector::endpointPath() const { return m_endpointPath; }

bool RemoteCollector::start(quint16 p)
{
    if (m_server->isListening() && m_server->serverPort() == p)
        return true;  // already listening on the requested port
    stop();
    if (!m_server->listen(QHostAddress::Any, p)) {
        m_errorString = m_server->errorString();
        emit statusChanged(QStringLiteral("listen failed: %1").arg(m_errorString));
        return false;
    }
    emit statusChanged(QStringLiteral("listening on :%1%2").arg(m_server->serverPort()).arg(m_endpointPath));
    return true;
}

void RemoteCollector::stop()
{
    const auto socks = m_buffers.keys();
    for (QTcpSocket *s : socks) s->disconnectFromHost();
    m_buffers.clear();
    if (m_server->isListening()) m_server->close();
    emit statusChanged(QStringLiteral("stopped"));
}

void RemoteCollector::setEndpointPath(const QString &path)
{
    m_endpointPath = path.isEmpty() ? QStringLiteral("/ingest") : path;
    if (!m_endpointPath.startsWith('/')) m_endpointPath.prepend('/');
}

void RemoteCollector::setAllowlist(const QString &text)
{
    m_allowlistText = text;
    m_allowedIpv4.clear();
    m_allowedCidr.clear();
    const QStringList parts = text.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        int slash = part.indexOf('/');
        if (slash > 0) {
            QHostAddress net(part.left(slash));
            bool ok = false;
            int prefix = part.mid(slash + 1).toInt(&ok);
            if (ok && net.protocol() == QAbstractSocket::IPv4Protocol)
                m_allowedCidr.append({net.toIPv4Address(), prefix});
        } else {
            QHostAddress a(part);
            if (a.protocol() == QAbstractSocket::IPv4Protocol)
                m_allowedIpv4.insert(a.toIPv4Address());
        }
    }
}

bool RemoteCollector::ipAllowed(const QHostAddress &addr) const
{
    if (m_allowedIpv4.isEmpty() && m_allowedCidr.isEmpty())
        return true;  // empty allowlist = allow all
    QHostAddress v4 = addr;
    if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
        bool ok = false;
        QHostAddress mapped = QHostAddress(addr.toString().remove("::ffff:"));
        if (mapped.protocol() == QAbstractSocket::IPv4Protocol) v4 = mapped; else Q_UNUSED(ok);
    }
    if (v4.protocol() != QAbstractSocket::IPv4Protocol) return false;
    quint32 ip = v4.toIPv4Address();
    if (m_allowedIpv4.contains(ip)) return true;
    for (const auto &cidr : m_allowedCidr) {
        int prefix = cidr.second;
        if (prefix < 0 || prefix > 32) continue;
        quint32 mask = prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - prefix));
        if ((ip & mask) == (cidr.first & mask)) return true;
    }
    return false;
}

void RemoteCollector::onNewConnection()
{
    while (QTcpSocket *s = m_server->nextPendingConnection()) {
        if (!ipAllowed(s->peerAddress())) {
            emit statusChanged(QStringLiteral("rejected %1 (not in allowlist)").arg(s->peerAddress().toString()));
            s->disconnectFromHost();
            s->deleteLater();
            continue;
        }
        m_buffers.insert(s, QByteArray());
        connect(s, &QTcpSocket::readyRead, this, &RemoteCollector::onSocketReadyRead);
        connect(s, &QTcpSocket::disconnected, this, &RemoteCollector::onSocketDisconnected);
    }
}

void RemoteCollector::onSocketReadyRead()
{
    QTcpSocket *s = qobject_cast<QTcpSocket*>(sender());
    if (!s) return;

    // Make a local copy of the buffer and work on it. The processing loop may
    // close the socket, which triggers onSocketDisconnected() and removes the
    // entry from m_buffers. Holding a reference across that call would dangle.
    QByteArray buf = m_buffers.take(s);
    buf += s->readAll();

    // Process complete HTTP requests (header end + content-length bytes).
    for (;;) {
        int hdrEnd = buf.indexOf("\r\n\r\n");
        if (hdrEnd < 0) {
            m_buffers.insert(s, buf);
            return;
        }
        QByteArray header = buf.left(hdrEnd);
        int contentLen = 0;
        const QList<QByteArray> lines = header.split('\n');
        for (const QByteArray &ln : lines) {
            if (ln.toLower().startsWith("content-length:"))
                contentLen = ln.mid(15).trimmed().toInt();
        }
        if (buf.size() < hdrEnd + 4 + contentLen) {
            m_buffers.insert(s, buf);
            return;  // wait for body
        }
        QByteArray body = buf.mid(hdrEnd + 4, contentLen);
        QByteArray request = buf.left(hdrEnd + 4 + contentLen);
        buf.remove(0, hdrEnd + 4 + contentLen);
        processHttpRequest(s, request);
        // If the socket was closed during processing, discard the rest.
        if (!m_buffers.contains(s) && s->state() == QAbstractSocket::UnconnectedState)
            return;
    }
}

void RemoteCollector::processHttpRequest(QTcpSocket *sock, const QByteArray &raw)
{
    int hdrEnd = raw.indexOf("\r\n\r\n");
    QByteArray header = raw.left(hdrEnd);
    QByteArray body = raw.mid(hdrEnd + 4);
    QList<QByteArray> lines = header.split('\n');
    QString requestLine = QString::fromUtf8(lines.value(0)).trimmed();
    QString method, path;
    {
        const QStringList parts = requestLine.split(' ');
        if (parts.size() >= 2) { method = parts[0]; path = parts[1]; }
    }

    auto reply = [&](int code, const QByteArray &text) {
        QByteArray reason = code == 200 ? "OK" : "Error";
        QByteArray resp = QByteArray("HTTP/1.1 ") + QByteArray::number(code) + " " + reason +
            "\r\nContent-Type: text/plain\r\nContent-Length: " + QByteArray::number(text.size()) +
            "\r\nConnection: close\r\n\r\n" + text;
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    };

    if (method != "POST" || !path.startsWith(m_endpointPath)) {
        reply(404, "not found");
        return;
    }

    QJsonParseError perr{};
    QJsonDocument doc = QJsonDocument::fromJson(body, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        reply(400, "bad json");
        return;
    }
    QJsonObject root = doc.object();
    QString hostname = root.value(QStringLiteral("hostname")).toString();
    if (hostname.isEmpty()) hostname = sock->peerAddress().toString();

    QVector<SensorReading> out;
    const QJsonArray data = root.value(QStringLiteral("data")).toArray();
    for (const QJsonValue &v : data) {
        QJsonObject o = v.toObject();
        QString sensor = o.value(QStringLiteral("sensor")).toString();
        if (sensor.isEmpty()) continue;
        QString unit = o.value(QStringLiteral("unit")).toString();
        // Only accept temperatures with an explicit °C or °F unit.
        if (unit != QStringLiteral("°C") && unit != QStringLiteral("°F") &&
            unit != QStringLiteral("C") && unit != QStringLiteral("F")) {
            emit statusChanged(QStringLiteral("ignored %1/%2: missing unit").arg(hostname).arg(sensor));
            continue;
        }
        const QJsonValue val = o.value(QStringLiteral("value"));
        if (!val.isDouble()) {
            emit statusChanged(QStringLiteral("ignored %1/%2: invalid value").arg(hostname).arg(sensor));
            continue;
        }
        double value = val.toDouble();
        SensorReading r;
        r.chipName = hostname;
        r.featureName = hostname + QStringLiteral("/") + sensor;
        r.label = sensor;
        r.path = r.featureName;
        r.value = value;
        r.unit = unit == QStringLiteral("F") ? QStringLiteral("°F") : (unit == QStringLiteral("C") ? QStringLiteral("°C") : unit);
        r.valid = true;
        out << r;
    }
    if (!out.isEmpty())
        emit readingsReceived(hostname, out);
    reply(200, "ok");
}

void RemoteCollector::onSocketDisconnected()
{
    QTcpSocket *s = qobject_cast<QTcpSocket*>(sender());
    if (!s) return;
    m_buffers.remove(s);
    s->deleteLater();
}
