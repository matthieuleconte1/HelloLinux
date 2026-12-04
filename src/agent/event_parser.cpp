#include "agent/event_parser.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <optional>

namespace hello::agent {

namespace {

using K = Event::Kind;

// `event.get(key) or ""` du Python : chaîne, sinon texte vide.
QString str(const QJsonObject& o, const QString& key) {
    const QJsonValue v = o.value(key);
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(v.toDouble());
    return {};
}

std::optional<QString> stripped(const QJsonValue& data, const QString& key) {
    if (!data.isObject()) return std::nullopt;
    const QJsonValue v = data.toObject().value(key);
    if (!v.isString()) return std::nullopt;
    return v.toString().trimmed();
}

QString fileName(const QJsonValue& data, const QString& key) {
    const auto path = stripped(data, key);
    if (!path || path->isEmpty()) return QStringLiteral("un fichier");
    return path->mid(path->lastIndexOf(u'/') + 1);
}

QString commandStep(const QJsonValue& data) {
    const auto command = stripped(data, QStringLiteral("command"));
    if (!command || command->isEmpty()) return QStringLiteral("Lance une commande");
    QString text = *command;
    return QStringLiteral("$ ") + text.replace(u'\n', QStringLiteral(" ⏎ "));
}

QString searchStep(const QJsonValue& data) {
    const auto query = stripped(data, QStringLiteral("query"));
    if (!query || query->isEmpty()) return QStringLiteral("Cherche sur le web");
    return QStringLiteral("Cherche « %1 »").arg(*query);
}

std::vector<Event> hermes(const QJsonObject& event) {
    std::vector<Event> out;
    if (const QString session = str(event, QStringLiteral("session_id")); !session.isEmpty())
        out.push_back({K::Session, session});
    const QString kind = str(event, QStringLiteral("type"));
    if (kind == u"tool_use") {
        out.push_back(
            {K::Step, hermesStep(str(event, QStringLiteral("name")), event.value(QStringLiteral("input")))});
    } else if (kind == u"text") {
        out.push_back({K::Text, str(event, QStringLiteral("text"))});
    } else if (kind == u"result") {
        const QString text = str(event, QStringLiteral("text")).trimmed();
        if (!text.isEmpty()) {
            out.push_back({K::Final, text});
        } else {
            const QString error = str(event, QStringLiteral("error"));
            out.push_back({K::Failure, error.isEmpty() ? QStringLiteral("Aucune réponse.") : error});
        }
    }
    return out;
}

std::vector<Event> claude(const QJsonObject& event) {
    const QString kind = str(event, QStringLiteral("type"));
    if (kind == u"system") {
        const QString session = str(event, QStringLiteral("session_id"));
        if (str(event, QStringLiteral("subtype")) == u"init" && !session.isEmpty())
            return {{K::Session, session}};
    } else if (kind == u"stream_event") {
        const QJsonObject inner = event.value(QStringLiteral("event")).toObject();
        const QJsonObject delta = inner.value(QStringLiteral("delta")).toObject();
        if (str(inner, QStringLiteral("type")) == u"content_block_delta" &&
            str(delta, QStringLiteral("type")) == u"text_delta")
            return {{K::Text, str(delta, QStringLiteral("text"))}};
    } else if (kind == u"assistant") {
        std::vector<Event> out;
        const QJsonArray content =
            event.value(QStringLiteral("message")).toObject().value(QStringLiteral("content")).toArray();
        for (const QJsonValue& c : content) {
            const QJsonObject block = c.toObject();
            if (c.isObject() && str(block, QStringLiteral("type")) == u"tool_use")
                out.push_back({K::Step, claudeStep(str(block, QStringLiteral("name")),
                                                   block.value(QStringLiteral("input")))});
        }
        return out;
    } else if (kind == u"result") {
        const QString text = str(event, QStringLiteral("result")).trimmed();
        if (event.value(QStringLiteral("is_error")).toBool() || text.isEmpty())
            return {{K::Failure, text.isEmpty() ? QStringLiteral("Aucune réponse.") : text}};
        return {{K::Final, text}};
    }
    return {};
}

} // namespace

EventParser::EventParser(QString engine) : m_engine(std::move(engine)) {}

std::vector<Event> EventParser::feed(QStringView line) {
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return {};
    const QJsonObject event = doc.object();
    if (m_engine == u"claude") return claude(event);
    if (m_engine == u"codex") return codex(event);
    return hermes(event);
}

std::vector<Event> EventParser::codex(const QJsonObject& event) {
    const QJsonObject item = event.value(QStringLiteral("item")).toObject();
    const QString kind = str(event, QStringLiteral("type"));
    const QString itemKind = str(item, QStringLiteral("type"));
    if (kind == u"thread.started") {
        const QString thread = str(event, QStringLiteral("thread_id"));
        return thread.isEmpty() ? std::vector<Event>{} : std::vector<Event>{{K::Session, thread}};
    }
    if (kind == u"item.started") {
        if (itemKind == u"command_execution")
            return {{K::Step, QStringLiteral("$ ") + unwrapShell(str(item, QStringLiteral("command")))}};
        if (itemKind == u"web_search") {
            const QString query = str(item, QStringLiteral("query"));
            return {{K::Step, query.isEmpty() ? QStringLiteral("Cherche sur le web")
                                              : QStringLiteral("Cherche « %1 »").arg(query)}};
        }
        if (itemKind == u"file_change") return {{K::Step, QStringLiteral("Modifie des fichiers")}};
        if (itemKind == u"mcp_tool_call") {
            const QString tool = str(item, QStringLiteral("tool"));
            return {{K::Step, tool.isEmpty() ? QStringLiteral("Utilise un outil") : tool}};
        }
    } else if (kind == u"item.completed" && itemKind == u"agent_message") {
        const QString text = str(item, QStringLiteral("text"));
        m_lastMessage = text;
        return {{K::Text, text + QStringLiteral("\n\n")}};
    } else if (kind == u"turn.completed") {
        const QString text = m_lastMessage.trimmed();
        if (!text.isEmpty()) return {{K::Final, text}};
        return {{K::Failure, m_lastError.value_or(QStringLiteral("Aucune réponse."))}};
    } else if (kind == u"turn.failed") {
        const QString message =
            str(event.value(QStringLiteral("error")).toObject(), QStringLiteral("message"));
        if (!message.isEmpty()) return {{K::Failure, message}};
        return {{K::Failure, m_lastError.value_or(QStringLiteral("Codex a échoué."))}};
    } else if (kind == u"error") {
        const QString message = str(event, QStringLiteral("message"));
        m_lastError = message.isEmpty() ? std::nullopt : std::optional<QString>(message);
    }
    return {};
}

QString unwrapShell(const QString& command) {
    static const QRegularExpression PREFIX(QStringLiteral(R"(^(?:/\S*/)?\w+ -l?c )"),
                                           QRegularExpression::UseUnicodePropertiesOption);
    const QRegularExpressionMatch m = PREFIX.match(command);
    if (!m.hasMatch()) return command;
    QString inner = command.mid(m.capturedEnd());
    if (inner.size() >= 2 && (inner.front() == u'"' || inner.front() == u'\'') &&
        inner.back() == inner.front())
        inner = inner.mid(1, inner.size() - 2);
    return inner.replace(QStringLiteral("\\\""), QStringLiteral("\""));
}

QString hermesStep(const QString& name, const QJsonValue& input) {
    if (name == u"terminal") return commandStep(input);
    if (name == u"web_search") return searchStep(input);
    if (name == u"vision_analyze") return QStringLiteral("Regarde l'image");
    if (name == u"read_file") return QStringLiteral("Lit ") + fileName(input, QStringLiteral("path"));
    if (name == u"write_file" || name == u"patch")
        return QStringLiteral("Écrit ") + fileName(input, QStringLiteral("path"));
    if (name == u"search_files") return QStringLiteral("Cherche des fichiers");
    if (name == u"web_extract") return QStringLiteral("Lit une page web");
    if (name == u"execute_code") return QStringLiteral("Exécute du code");
    if (name == u"todo_list") return QStringLiteral("Planifie les étapes");
    return name.startsWith(QLatin1String("browser")) ? QStringLiteral("Navigue dans le navigateur") : name;
}

QString claudeStep(const QString& name, const QJsonValue& input) {
    if (name == u"Bash") return commandStep(input);
    if (name == u"WebSearch") return searchStep(input);
    if (name == u"Read") return QStringLiteral("Lit ") + fileName(input, QStringLiteral("file_path"));
    if (name == u"Write" || name == u"Edit" || name == u"MultiEdit" || name == u"NotebookEdit")
        return QStringLiteral("Écrit ") + fileName(input, QStringLiteral("file_path"));
    if (name == u"Glob" || name == u"Grep") return QStringLiteral("Cherche des fichiers");
    if (name == u"WebFetch") return QStringLiteral("Lit une page web");
    if (name == u"TodoWrite") return QStringLiteral("Planifie les étapes");
    if (name == u"Task" || name == u"Agent") return QStringLiteral("Délègue une sous-tâche");
    return name;
}

} // namespace hello::agent
