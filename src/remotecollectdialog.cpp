#include "remotecollectdialog.h"
#include "remotecollector.h"
#include "translationmanager.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QHBoxLayout>

RemoteCollectDialog::RemoteCollectDialog(RemoteCollector *collector, QWidget *parent)
    : QDialog(parent), m_collector(collector)
{
    setWindowTitle(QT_TR("RemoteCollectSettings"));
    setMinimumWidth(520);

    QVBoxLayout *main = new QVBoxLayout(this);
    QFormLayout *form = new QFormLayout;

    m_portSpin = new QSpinBox(this);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(8000);
    form->addRow(QT_TR("ListenPort") + ":", m_portSpin);

    m_allowEdit = new QLineEdit(this);
    m_allowEdit->setPlaceholderText(QT_TR("AllowlistPlaceholder"));
    form->addRow(QT_TR("IPAllowlist") + ":", m_allowEdit);

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setText("/ingest");
    form->addRow(QT_TR("EndpointPath") + ":", m_pathEdit);

    main->addLayout(form);

    QLabel *hint = new QLabel(QT_TR("AllowlistHint"), this);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray; font-size: 11px;");
    main->addWidget(hint);

    QHBoxLayout *btnRow = new QHBoxLayout;
    m_startStopBtn = new QPushButton(this);
    connect(m_startStopBtn, &QPushButton::clicked, this, &RemoteCollectDialog::onStartStop);
    btnRow->addWidget(m_startStopBtn);
    m_statusLabel = new QLabel(this);
    btnRow->addWidget(m_statusLabel, 1);
    main->addLayout(btnRow);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Close, this);
    connect(box, &QDialogButtonBox::accepted, this, &RemoteCollectDialog::onSave);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::accept);
    main->addWidget(box);

    if (m_collector) {
        m_allowEdit->setText(m_collector->allowlistText());
        m_pathEdit->setText(m_collector->endpointPath());
        connect(m_collector, &RemoteCollector::statusChanged,
                this, [this](const QString &msg){ m_statusLabel->setText(msg); refreshState(); });
    }
    refreshState();
}

void RemoteCollectDialog::refreshState()
{
    bool running = m_collector && m_collector->isRunning();
    m_startStopBtn->setText(running ? QT_TR("StopRemoteCollect") : QT_TR("StartRemoteCollect"));
    if (!running && m_statusLabel->text().isEmpty())
        m_statusLabel->setText(QT_TR("RemoteStopped"));
}

void RemoteCollectDialog::onStartStop()
{
    if (!m_collector) return;
    if (m_collector->isRunning()) {
        m_collector->stop();
    } else {
        onSave();  // apply fields first
        m_collector->start(m_portSpin->value());
    }
    refreshState();
}

void RemoteCollectDialog::onSave()
{
    if (!m_collector) return;
    m_collector->setAllowlist(m_allowEdit->text());
    m_collector->setEndpointPath(m_pathEdit->text());
    accept();
}
