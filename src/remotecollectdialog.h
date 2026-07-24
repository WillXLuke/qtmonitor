#ifndef REMOTECOLLECTDIALOG_H
#define REMOTECOLLECTDIALOG_H

#include <QDialog>
#include <QString>

class QLineEdit;
class QSpinBox;
class QLabel;
class QPushButton;
class RemoteCollector;

// Settings + start/stop UI for the RemoteCollector: listen port, IP allowlist
// (comma/space separated IPs or CIDR), and the endpoint path (default
// "/ingest"). Start/stop applies immediately to the collector.
class RemoteCollectDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RemoteCollectDialog(RemoteCollector *collector, QWidget *parent = nullptr);

private slots:
    void onStartStop();
    void onSave();

private:
    void refreshState();

    RemoteCollector *m_collector = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QLineEdit *m_allowEdit = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QPushButton *m_startStopBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
};

#endif // REMOTECOLLECTDIALOG_H
