#include "exportdialog.h"
#include "temperaturemodel.h"
#include "translationmanager.h"
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QComboBox>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QRegularExpression>
#include <QDir>
#include <QDateTime>

ExportDialog::ExportDialog(TemperatureModel *model, QWidget *parent)
    : QDialog(parent), m_model(model)
{
    setupUi();
    populateSensors();
    updateTimeRange();
}

void ExportDialog::setupUi()
{
    setWindowTitle(QT_TR("Export") + " " + QT_TR("Report"));
    setMinimumWidth(520);
    QVBoxLayout *main = new QVBoxLayout(this);

    QGridLayout *grid = new QGridLayout();
    grid->addWidget(new QLabel(QT_TR("Format") + ":", this), 0, 0);
    m_formatCombo = new QComboBox(this);
    m_formatCombo->addItems({QT_TR("FormatCSV"), QT_TR("FormatImage")});
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExportDialog::onFormatChanged);
    grid->addWidget(m_formatCombo, 0, 1, 1, 2);

    grid->addWidget(new QLabel(QT_TR("SavePath") + ":", this), 1, 0);
    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setText(QDir::currentPath() + "/qtmonitor_report_"
        + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv");
    grid->addWidget(m_pathEdit, 1, 1);
    QPushButton *browse = new QPushButton(QT_TR("Browse"), this);
    connect(browse, &QPushButton::clicked, this, &ExportDialog::onBrowse);
    grid->addWidget(browse, 1, 2);

    grid->addWidget(new QLabel(QT_TR("TimeRange") + ":", this), 2, 0);
    QHBoxLayout *rangeLayout = new QHBoxLayout();
    m_startSpin = new QDoubleSpinBox(this);
    m_startSpin->setRange(0, 1e9);
    m_startSpin->setDecimals(1);
    m_startSpin->setSuffix(QT_TR("SecondUnit"));
    connect(m_startSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ExportDialog::onTimeRangeChanged);
    m_endSpin = new QDoubleSpinBox(this);
    m_endSpin->setRange(0, 1e9);
    m_endSpin->setDecimals(1);
    m_endSpin->setSuffix(QT_TR("SecondUnit"));
    connect(m_endSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ExportDialog::onTimeRangeChanged);
    rangeLayout->addWidget(new QLabel(QT_TR("From"), this));
    rangeLayout->addWidget(m_startSpin);
    rangeLayout->addWidget(new QLabel(QT_TR("To"), this));
    rangeLayout->addWidget(m_endSpin);
    grid->addLayout(rangeLayout, 2, 1, 1, 2);

    m_rangeLabel = new QLabel(QT_TR("AvailableRange") + ":", this);
    grid->addWidget(m_rangeLabel, 3, 0, 1, 3);

    m_statsCheck = new QCheckBox(QT_TR("IncludeStats"), this);
    grid->addWidget(m_statsCheck, 4, 0, 1, 3);

    main->addLayout(grid);

    main->addWidget(new QLabel(QT_TR("SelectSensors") + ":", this));
    m_sensorList = new QListWidget(this);
    m_sensorList->setSelectionMode(QAbstractItemView::MultiSelection);
    main->addWidget(m_sensorList);

    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *allBtn = new QPushButton(QT_TR("SelectAll"), this);
    QPushButton *noneBtn = new QPushButton(QT_TR("SelectNone"), this);
    connect(allBtn, &QPushButton::clicked, this, &ExportDialog::onSelectAll);
    connect(noneBtn, &QPushButton::clicked, this, &ExportDialog::onSelectNone);
    btnLayout->addWidget(allBtn);
    btnLayout->addWidget(noneBtn);
    btnLayout->addStretch();
    main->addLayout(btnLayout);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(box);
}

void ExportDialog::populateSensors()
{
    if (!m_model) return;
    m_sensorNames = m_model->sensorNames();
    m_sensorList->clear();
    for (const QString &name : m_sensorNames) {
        QListWidgetItem *item = new QListWidgetItem(name, m_sensorList);
        item->setSelected(true);
    }
}

void ExportDialog::updateTimeRange()
{
    if (!m_model || m_sensorNames.isEmpty()) return;
    double tMin = 1e9, tMax = 0;
    for (const QString &name : m_sensorNames) {
        QVector<double> t = m_model->timestampsFor(name);
        if (!t.isEmpty()) {
            tMin = qMin(tMin, t.first());
            tMax = qMax(tMax, t.last());
        }
    }
    m_startSpin->setRange(tMin, tMax);
    m_endSpin->setRange(tMin, tMax);
    m_startSpin->setValue(tMin);
    m_endSpin->setValue(tMax);
    m_rangeLabel->setText(QString("%1: %2 s ~ %3 s").arg(QT_TR("AvailableRange")).arg(tMin, 0, 'f', 1).arg(tMax, 0, 'f', 1));
}

QString ExportDialog::selectedFormat() const
{
    return m_formatCombo->currentText();
}

QStringList ExportDialog::selectedSensors() const
{
    QStringList out;
    for (QListWidgetItem *item : m_sensorList->selectedItems())
        out << item->text();
    return out;
}

QString ExportDialog::selectedPath() const
{
    return m_pathEdit->text();
}

bool ExportDialog::includeStatistics() const
{
    return m_statsCheck->isChecked();
}

double ExportDialog::startTime() const
{
    return m_startSpin->value();
}

double ExportDialog::endTime() const
{
    return m_endSpin->value();
}

void ExportDialog::onBrowse()
{
    QString filter = selectedFormat() == "CSV" ? "CSV (*.csv)" : "PNG (*.png);;JPEG (*.jpg);;BMP (*.bmp)";
    QString path = QFileDialog::getSaveFileName(this, QT_TR("SavePath"), m_pathEdit->text(), filter);
    if (!path.isEmpty()) m_pathEdit->setText(path);
}

void ExportDialog::onFormatChanged(int)
{
    QString path = m_pathEdit->text();
    if (selectedFormat() == "CSV" && !path.endsWith(".csv")) {
        path.replace(QRegularExpression("\\.(png|jpg|bmp)$"), ".csv");
        if (!path.endsWith(".csv")) path += ".csv";
    } else if (selectedFormat() == "Image" && !path.endsWith(".png")) {
        path.replace(QRegularExpression("\\.csv$"), ".png");
        if (!path.endsWith(".png")) path += ".png";
    }
    m_pathEdit->setText(path);
}

void ExportDialog::onSelectAll()
{
    for (int i = 0; i < m_sensorList->count(); ++i)
        m_sensorList->item(i)->setSelected(true);
}

void ExportDialog::onSelectNone()
{
    for (int i = 0; i < m_sensorList->count(); ++i)
        m_sensorList->item(i)->setSelected(false);
}

void ExportDialog::onTimeRangeChanged()
{
    if (m_endSpin->value() < m_startSpin->value())
        m_endSpin->setValue(m_startSpin->value());
}
