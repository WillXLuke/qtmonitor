#ifndef SENSORMANAGER_H
#define SENSORMANAGER_H

#include <QString>
#include <QStringList>
#include <QMap>
#include <QVector>

struct SensorReading
{
    QString chipName;
    QString featureName;
    QString label;
    QString path;
    double value = 0.0;
    bool valid = false;
    double min = 0.0;
    double max = 0.0;
    double crit = 0.0;
    QString unit = "°C";
};

class SensorManager
{
public:
    SensorManager();
    ~SensorManager();

    bool initialize();
    void shutdown();
    bool isAvailable() const;
    QVector<SensorReading> readTemperatures();
    QStringList sensorNames() const;
    SensorReading readingFor(const QString &name) const;

    static bool isRoot(); // to warn about missing sensors

private:
    bool detectSensors();
    double parseDouble(const QString &s) const;

    bool m_available = false;
    QMap<QString, SensorReading> m_lastReadings;
    QStringList m_names;
};

#endif // SENSORMANAGER_H
