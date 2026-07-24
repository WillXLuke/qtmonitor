#ifndef TRANSLATIONMANAGER_H
#define TRANSLATIONMANAGER_H

#include <QObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QLocale>

class TranslationManager : public QObject
{
    Q_OBJECT

public:
    enum Language
    {
        Auto = 0,
        Chinese = 1,
        English = 2
    };

    explicit TranslationManager(QObject *parent = nullptr);

    void setLanguage(Language lang);
    void setLanguageByLocale(const QLocale &locale);
    Language effectiveLanguage() const;
    QString languageName(Language lang) const;

    QString translate(const QString &key) const;

    static TranslationManager *instance();

signals:
    void languageChanged();

private:
    void loadChinese();
    void loadEnglish();

    QMap<QString, QString> m_currentMap;
    QMap<QString, QString> m_zhMap;
    QMap<QString, QString> m_enMap;
    Language m_language = Auto;
    Language m_effective = Auto;
};

#define QT_TR(key) TranslationManager::instance()->translate(key)

#endif // TRANSLATIONMANAGER_H
