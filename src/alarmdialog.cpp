#include "alarmdialog.h"
#include "translationmanager.h"
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QInputDialog>
#include <QLabel>

AlarmDialog::AlarmDialog(const QStringList &sensors, QWidget *parent)
    : QDialog(parent), m_sensors(sensors)
{
    setupUi();
}

void AlarmDialog::setupUi()
{
    setWindowTitle(QT_TR("Alarms"));
    setMinimumSize(540, 360);
    QVBoxLayout *main = new QVBoxLayout(this);

    // Global alarm enable row.
    QHBoxLayout *globalLayout = new QHBoxLayout();
    m_globalCheck = new QCheckBox(QT_TR("EnableAlarms"), this);
    m_globalCheck->setChecked(true);
    connect(m_globalCheck, &QCheckBox::toggled, this, &AlarmDialog::onGlobalToggled);
    globalLayout->addWidget(m_globalCheck);
    globalLayout->addStretch();
    main->addLayout(globalLayout);

    m_table = new QTableWidget(m_sensors.size(), 3, this);
    updateHeader();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);

    // Keep the "Enabled" checkbox column just wide enough for the check box,
    // and give the threshold column a comfortable width for the unit header.
    m_table->setColumnWidth(0, 30);
    m_table->setColumnWidth(2, 130);

    for (int i = 0; i < m_sensors.size(); ++i) {
        // Column 0: per-row enable checkbox. No text, no selectable empty space.
        QTableWidgetItem *checkItem = new QTableWidgetItem();
        checkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        checkItem->setCheckState(Qt::Unchecked);
        checkItem->setTextAlignment(Qt::AlignCenter);
        checkItem->setText(QString());
        m_table->setItem(i, 0, checkItem);

        QTableWidgetItem *nameItem = new QTableWidgetItem(m_sensors[i]);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 1, nameItem);

        QDoubleSpinBox *spin = new QDoubleSpinBox(this);
        spin->setRange(-20, 400);
        spin->setValue(defaultThreshold());
        spin->setDecimals(1);
        m_table->setCellWidget(i, 2, spin);
    }

    connect(m_table, &QTableWidget::cellChanged, this, &AlarmDialog::onCellChanged);

    main->addWidget(m_table);

    QHBoxLayout *btnLayout = new QHBoxLayout;
    QPushButton *allBtn = new QPushButton(QT_TR("SelectAll"), this);
    QPushButton *noneBtn = new QPushButton(QT_TR("SelectNone"), this);
    QPushButton *setAllBtn = new QPushButton(QT_TR("SetAllTo"), this);
    QPushButton *resetBtn = new QPushButton(QT_TR("ResetAll"), this);
    connect(allBtn, &QPushButton::clicked, this, &AlarmDialog::onSelectAll);
    connect(noneBtn, &QPushButton::clicked, this, &AlarmDialog::onSelectNone);
    connect(setAllBtn, &QPushButton::clicked, this, &AlarmDialog::onSetAllTo);
    connect(resetBtn, &QPushButton::clicked, this, &AlarmDialog::onResetAll);
    btnLayout->addWidget(allBtn);
    btnLayout->addWidget(noneBtn);
    btnLayout->addWidget(setAllBtn);
    btnLayout->addWidget(resetBtn);
    btnLayout->addStretch();
    main->addLayout(btnLayout);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(box);
}

void AlarmDialog::updateHeader()
{
    QString unit = m_celsius ? QStringLiteral("°C") : QStringLiteral("°F");
    m_table->setHorizontalHeaderLabels({QString(), QT_TR("Sensor"),
                                        QStringLiteral("%1 (%2)").arg(QT_TR("Threshold")).arg(unit)});
}

void AlarmDialog::setCelsius(bool celsius)
{
    if (m_celsius == celsius)
        return;
    m_celsius = celsius;
    updateHeader();
    for (int i = 0; i < m_sensors.size(); ++i) {
        QDoubleSpinBox *spin = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(i, 2));
        if (spin) {
            spin->blockSignals(true);
            double value = spin->value();
            if (celsius) {
                value = (value - 32.0) / 1.8;
            } else {
                value = value * 1.8 + 32.0;
            }
            spin->setRange(-20, 400);
            spin->setValue(value);
            spin->blockSignals(false);
        }
    }
}

QMap<QString, double> AlarmDialog::thresholds() const
{
    QMap<QString, double> out;
    for (int i = 0; i < m_sensors.size(); ++i) {
        QDoubleSpinBox *spin = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(i, 2));
        out[m_sensors[i]] = spin ? spin->value() : defaultThreshold();
    }
    return out;
}

QStringList AlarmDialog::enabledAlarms() const
{
    QStringList out;
    if (!m_globalCheck->isChecked())
        return out;
    for (int i = 0; i < m_sensors.size(); ++i) {
        if (m_table->item(i, 0)->checkState() == Qt::Checked)
            out << m_sensors[i];
    }
    return out;
}

bool AlarmDialog::alarmsEnabled() const
{
    return m_globalCheck->isChecked();
}

void AlarmDialog::setThresholds(const QMap<QString, double> &thresholds)
{
    for (int i = 0; i < m_sensors.size(); ++i) {
        if (thresholds.contains(m_sensors[i])) {
            QDoubleSpinBox *spin = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(i, 2));
            if (spin) spin->setValue(thresholds.value(m_sensors[i]));
        }
    }
}

void AlarmDialog::setEnabledAlarms(const QStringList &enabled)
{
    for (int i = 0; i < m_sensors.size(); ++i) {
        m_table->item(i, 0)->setCheckState(enabled.contains(m_sensors[i]) ? Qt::Checked : Qt::Unchecked);
    }
}

void AlarmDialog::setAlarmsEnabled(bool enabled)
{
    m_globalCheck->setChecked(enabled);
    onGlobalToggled(enabled);
}

void AlarmDialog::onSelectAll()
{
    for (int i = 0; i < m_sensors.size(); ++i)
        m_table->item(i, 0)->setCheckState(Qt::Checked);
}

void AlarmDialog::onSelectNone()
{
    for (int i = 0; i < m_sensors.size(); ++i)
        m_table->item(i, 0)->setCheckState(Qt::Unchecked);
}

void AlarmDialog::onSetAllTo()
{
    bool ok = false;
    double value = QInputDialog::getDouble(this, QT_TR("SetAllTo"), QT_TR("Threshold"),
                                           defaultThreshold(), -20, 400, 1, &ok);
    if (!ok)
        return;
    for (int i = 0; i < m_sensors.size(); ++i) {
        QDoubleSpinBox *spin = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(i, 2));
        if (spin) spin->setValue(value);
    }
}

void AlarmDialog::onResetAll()
{
    for (int i = 0; i < m_sensors.size(); ++i) {
        QDoubleSpinBox *spin = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(i, 2));
        if (spin) spin->setValue(defaultThreshold());
        m_table->item(i, 0)->setCheckState(Qt::Unchecked);
    }
}

void AlarmDialog::onGlobalToggled(bool checked)
{
    m_table->setEnabled(checked);
    // When global is unchecked, the row-level check boxes are still visible but
    // the table is disabled, so they cannot be edited. Values are preserved.
}

void AlarmDialog::onCellChanged(int, int)
{
    // Placeholder for future use
}
