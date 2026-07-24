#ifndef ALARMDIALOG_H
#define ALARMDIALOG_H

#include <QDialog>
#include <QMap>
#include <QString>

class AlarmDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AlarmDialog(const QStringList &sensors, QWidget *parent = nullptr);

    QMap<QString, double> thresholds() const;
    QStringList enabledAlarms() const;
    bool alarmsEnabled() const;

    void setThresholds(const QMap<QString, double> &thresholds);
    void setEnabledAlarms(const QStringList &enabled);
    void setAlarmsEnabled(bool enabled);
    void setCelsius(bool celsius);

private slots:
    void onSelectAll();
    void onSelectNone();
    void onSetAllTo();
    void onResetAll();
    void onGlobalToggled(bool checked);
    void onCellChanged(int row, int column);

private:
    void setupUi();
    void updateHeader();
    double defaultThreshold() const { return 80.0; }

    QStringList m_sensors;
    class QTableWidget *m_table = nullptr;
    class QCheckBox *m_globalCheck = nullptr;
    QMap<QString, double> m_thresholds;
    bool m_celsius = true;
};

#endif // ALARMDIALOG_H
