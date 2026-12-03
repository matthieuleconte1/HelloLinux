#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariant>

namespace hello {

// settings.json, relu et réécrit comme Hello 2.1 : seules les valeurs qui diffèrent des défauts sont écrites,
// les clés inconnues sont conservées.
class Settings : public QObject {
    Q_OBJECT

public:
    explicit Settings(QString path, QObject* parent = nullptr);
    ~Settings() override;

    Q_INVOKABLE QVariant value(const QString& key) const;
    Q_INVOKABLE void setValue(const QString& key, const QVariant& v);
    void flush();

    static const QJsonObject& defaults();

signals:
    void changed(const QString& key);

private:
    QJsonValue effective(const QString& key) const;

    QString m_path;
    QJsonObject m_file;
    QTimer m_saveTimer;
};

} // namespace hello
