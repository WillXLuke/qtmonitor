#include "remotesyncdialog.h"
#include "remotesyncmanager.h"
#include "translationmanager.h"
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QSpinBox>
#include <QCheckBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QPushButton>
#include <QLabel>
#include <QStandardPaths>

RemoteSyncDialog::RemoteSyncDialog(const QStringList &allSensors, QWidget *parent)
    : QDialog(parent), m_allSensors(allSensors)
{
    setupUi();
    populateSensors();
}

void RemoteSyncDialog::setupUi()
{
    setWindowTitle(QT_TR("RemoteSyncSettings"));
    setMinimumSize(540, 400);
    QVBoxLayout *main = new QVBoxLayout(this);

    QFormLayout *form = new QFormLayout;
    m_enableCheck = new QCheckBox(QT_TR("RemoteSync"), this);
    form->addRow(m_enableCheck);

    m_urlEdit = new QLineEdit(this);
    m_urlEdit->setPlaceholderText("http://127.0.0.1:8000/ingest");
    form->addRow(QT_TR("TargetURL") + ":", m_urlEdit);

    m_intervalSpin = new QSpinBox(this);
    m_intervalSpin->setRange(100, 60000);
    m_intervalSpin->setSingleStep(100);
    m_intervalSpin->setSuffix(QT_TR("MillisecondUnit"));
    m_intervalSpin->setValue(1000);
    form->addRow(QT_TR("SendInterval") + ":", m_intervalSpin);

    main->addLayout(form);

    main->addWidget(new QLabel(QT_TR("SelectSensors") + ":", this));
    m_sensorTable = new QTableWidget(m_allSensors.size(), 1, this);
    m_sensorTable->setHorizontalHeaderLabels({QT_TR("Sensor")});
    m_sensorTable->horizontalHeader()->setStretchLastSection(true);
    m_sensorTable->verticalHeader()->setVisible(false);
    m_sensorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sensorTable->setSelectionMode(QAbstractItemView::NoSelection);

    QHBoxLayout *btnLayout = new QHBoxLayout;
    QPushButton *allBtn = new QPushButton(QT_TR("SelectAll"), this);
    QPushButton *noneBtn = new QPushButton(QT_TR("SelectNone"), this);
    QPushButton *testBtn = new QPushButton(QT_TR("TestSend"), this);
    connect(allBtn, &QPushButton::clicked, this, &RemoteSyncDialog::onSelectAll);
    connect(noneBtn, &QPushButton::clicked, this, &RemoteSyncDialog::onSelectNone);
    connect(testBtn, &QPushButton::clicked, this, &RemoteSyncDialog::onTest);
    btnLayout->addWidget(allBtn);
    btnLayout->addWidget(noneBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(testBtn);
    main->addLayout(btnLayout);
    main->addWidget(m_sensorTable, 1);

    m_statusLabel = new QLabel(this);
    main->addWidget(m_statusLabel);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, [this]() {
        if (m_manager) {
            m_manager->setEnabled(m_enableCheck->isChecked());
            m_manager->setUrl(m_urlEdit->text());
            m_manager->setIntervalMs(m_intervalSpin->value());
            QStringList sel;
            for (int i = 0; i < m_sensorTable->rowCount(); ++i) {
                if (m_sensorTable->item(i, 0)->checkState() == Qt::Checked)
                    sel << m_sensorTable->item(i, 0)->text();
            }
            m_manager->setSelectedSensors(sel);
        }
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(box);
}

void RemoteSyncDialog::populateSensors()
{
    for (int i = 0; i < m_allSensors.size(); ++i) {
        QTableWidgetItem *item = new QTableWidgetItem(m_allSensors[i]);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        m_sensorTable->setItem(i, 0, item);
    }
}

void RemoteSyncDialog::setManager(RemoteSyncManager *manager)
{
    m_manager = manager;
    if (m_manager) {
        m_enableCheck->setChecked(m_manager->isEnabled());
        m_urlEdit->setText(m_manager->url());
        m_intervalSpin->setValue(m_manager->intervalMs());
        QStringList sel = m_manager->selectedSensors();
        QSet<QString> selSet(sel.begin(), sel.end());
        for (int i = 0; i < m_sensorTable->rowCount(); ++i) {
            QTableWidgetItem *item = m_sensorTable->item(i, 0);
            if (selSet.isEmpty()) {
                item->setCheckState(Qt::Checked);
            } else {
                item->setCheckState(selSet.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
            }
        }
        connect(m_manager, &RemoteSyncManager::sendFinished,
                this, [this](bool ok, const QString &msg) {
            m_statusLabel->setText(ok ? QT_TR("TestSuccess") : QString(QT_TR("TestFailed")).arg(msg));
        });
    }
}

void RemoteSyncDialog::onSelectAll()
{
    for (int i = 0; i < m_sensorTable->rowCount(); ++i)
        m_sensorTable->item(i, 0)->setCheckState(Qt::Checked);
}

void RemoteSyncDialog::onSelectNone()
{
    for (int i = 0; i < m_sensorTable->rowCount(); ++i)
        m_sensorTable->item(i, 0)->setCheckState(Qt::Unchecked);
}

void RemoteSyncDialog::onTest()
{
    if (!m_manager) return;
    QVector<SensorReading> empty;
    m_manager->setEnabled(true);
    m_manager->setUrl(m_urlEdit->text());
    m_manager->setIntervalMs(m_intervalSpin->value());
    m_manager->maybeSend(empty, 0.0, "test");
    m_statusLabel->setText(QT_TR("TestTriggered"));
}
