#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringView>
#include <optional>
#include <vector>

namespace hello::agent {

// Événement commun aux trois fournisseurs (engines.py:EventParser).
struct Event {
    enum class Kind { Session, Step, Text, Final, Failure };
    Kind kind;
    QString value;

    bool operator==(const Event&) const = default;
};

// Lit le flux JSON d'un fournisseur, ligne par ligne, et le traduit en événements communs.
class EventParser {
public:
    explicit EventParser(QString engine);

    std::vector<Event> feed(QStringView line);

private:
    std::vector<Event> codex(const QJsonObject& event);

    QString m_engine;
    QString m_lastMessage;
    std::optional<QString> m_lastError;
};

// « /usr/bin/bash -lc "ls && date" » ou « bash -lc date » → la commande elle-même.
QString unwrapShell(const QString& command);
// Étape lisible d'après un appel d'outil de Hermes ou de Claude Code.
QString hermesStep(const QString& name, const QJsonValue& input);
QString claudeStep(const QString& name, const QJsonValue& input);

} // namespace hello::agent
