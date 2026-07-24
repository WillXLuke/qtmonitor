#ifndef EXPORTDIALOG_H
#define EXPORTDIALOG_H

#include <QDialog>
#include <QStringList>
#include "temperaturemodel.h"

class ExportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ExportDialog(TemperatureModel *model, QWidget *parent = nullptr);

    QString selectedFormat() const;
    QStringList selectedSensors() const;
    QString selectedPath() const;
    bool includeStatistics() const;
    double startTime() const;
    double endTime() const;

private slots:
    void onBrowse();
    void onFormatChanged(int index);
    void onSelectAll();
    void onSelectNone();
    void onTimeRangeChanged();

private:
    void setupUi();
    void populateSensors();
    void updateTimeRange();

    TemperatureModel *m_model = nullptr;

    class QComboBox *m_formatCombo = nullptr;
    class QListWidget *m_sensorList = nullptr;
    class QLineEdit *m_pathEdit = nullptr;
    class QCheckBox *m_statsCheck = nullptr;
    class QDoubleSpinBox *m_startSpin = nullptr;
    class QDoubleSpinBox *m_endSpin = nullptr;
    class QLabel *m_rangeLabel = nullptr;

    QStringList m_sensorNames;
};

#endif // EXPORTDIALOG_H
