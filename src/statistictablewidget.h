#ifndef STATISTICTABLEWIDGET_H
#define STATISTICTABLEWIDGET_H

#include <QTableWidget>
#include <QMap>
#include <QColor>
#include "temperaturemodel.h"

class StatisticTableWidget : public QTableWidget
{
    Q_OBJECT

public:
    explicit StatisticTableWidget(QWidget *parent = nullptr);
    void setTemperatureModel(TemperatureModel *model);
    void setUnit(const QString &unit);
    void setSensorColors(const QMap<QString, QColor> &colors);
    void setTimeWindowSeconds(int seconds);
    void refresh();
    void retranslateHeaders();

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    TemperatureModel *m_model = nullptr;
    QString m_unit = "°C";
    int m_timeWindowSeconds = 15;
    QMap<QString, QColor> m_sensorColors;
    // Number of sensor rows we laid out columns for. Column widths are only
    // recomputed when this changes, not on every refresh.
    int m_knownSensorCount = -1;
};

#endif // STATISTICTABLEWIDGET_H
