#include "sensormanager.h"
#include <sensors/sensors.h>
#include <QDebug>
#include <QRegularExpression>
#include <QtMath>
#include <QDateTime>
#include <unistd.h>

SensorManager::SensorManager()
{
}

SensorManager::~SensorManager()
{
    shutdown();
}

bool SensorManager::initialize()
{
    m_available = false;
    m_names.clear();
    m_lastReadings.clear();

    int err = sensors_init(nullptr);
    if (err != 0) {
        qWarning() << "sensors_init failed:" << err;
        return false;
    }

    m_available = detectSensors();
    return m_available;
}

void SensorManager::shutdown()
{
    sensors_cleanup();
    m_available = false;
}

bool SensorManager::isAvailable() const
{
    return m_available;
}

bool SensorManager::isRoot()
{
    return getuid() == 0;
}

bool SensorManager::detectSensors()
{
    const sensors_chip_name *chip;
    int chip_nr = 0;
    m_names.clear();
    m_lastReadings.clear();

    while ((chip = sensors_get_detected_chips(nullptr, &chip_nr)) != nullptr) {
        char chipLabel[256];
        sensors_snprintf_chip_name(chipLabel, sizeof(chipLabel), chip);
        QString chipName = QString::fromLocal8Bit(chipLabel);

        const sensors_feature *feature;
        int feat_nr = 0;
        while ((feature = sensors_get_features(chip, &feat_nr)) != nullptr) {
            if (feature->type != SENSORS_FEATURE_TEMP)
                continue;

            const sensors_subfeature *sub;
            int sub_nr = 0;
            double value = 0.0;
            bool hasValue = false;

            while ((sub = sensors_get_all_subfeatures(chip, feature, &sub_nr)) != nullptr) {
                if (sub->type != SENSORS_SUBFEATURE_TEMP_INPUT)
                    continue;
                double v = 0;
                if (sensors_get_value(chip, sub->number, &v) == 0) {
                    value = v;
                    hasValue = true;
                }
            }

            if (hasValue) {
                const char *label = sensors_get_label(chip, feature);
                QString featLabel = label ? QString::fromLocal8Bit(label) : QString("temp%1").arg(feature->number);
                free(const_cast<char*>(label));

                SensorReading r;
                r.chipName = chipName;
                r.featureName = chipName + "/" + featLabel;
                r.label = featLabel;
                r.path = r.featureName;
                r.value = value;
                r.valid = true;
                r.unit = "°C";

                m_lastReadings[r.featureName] = r;
                m_names << r.featureName;
            }
        }
    }

    return !m_names.isEmpty();
}

QVector<SensorReading> SensorManager::readTemperatures()
{
    QVector<SensorReading> out;
    if (!m_available) {
        SensorReading r;
        r.chipName = "演示";
        r.featureName = "演示/DummyTemp";
        r.label = "DummyTemp";
        r.path = r.featureName;
        r.value = 35.0 + 15.0 * qSin(QDateTime::currentDateTime().toMSecsSinceEpoch() / 5000.0);
        r.valid = true;
        out << r;
        return out;
    }

    detectSensors();
    for (auto it = m_lastReadings.begin(); it != m_lastReadings.end(); ++it) {
        out << it.value();
    }
    return out;
}

QStringList SensorManager::sensorNames() const
{
    if (m_names.isEmpty()) {
        return QStringList{ "演示/DummyTemp" };
    }
    return m_names;
}

SensorReading SensorManager::readingFor(const QString &name) const
{
    return m_lastReadings.value(name);
}

double SensorManager::parseDouble(const QString &s) const
{
    bool ok = false;
    double v = s.toDouble(&ok);
    return ok ? v : 0.0;
}
