#ifndef REMOTESYNCDIALOG_H
#define REMOTESYNCDIALOG_H

#include <QDialog>
#include <QStringList>
#include "remotesyncmanager.h"

class RemoteSyncManager;

class RemoteSyncDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RemoteSyncDialog(const QStringList &allSensors, QWidget *parent = nullptr);

    void setManager(RemoteSyncManager *manager);

private slots:
    void onSelectAll();
    void onSelectNone();
    void onTest();

private:
    void setupUi();
    void populateSensors();

    RemoteSyncManager *m_manager = nullptr;
    QStringList m_allSensors;
    class QLineEdit *m_urlEdit = nullptr;
    class QSpinBox *m_intervalSpin = nullptr;
    class QCheckBox *m_enableCheck = nullptr;
    class QTableWidget *m_sensorTable = nullptr;
    class QLabel *m_statusLabel = nullptr;
};

#endif // REMOTESYNCDIALOG_H
