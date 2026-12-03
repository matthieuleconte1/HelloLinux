#include "features/shell/shell_history.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <algorithm>
#include <array>
#include <set>

#include "core/json_store.hpp"
#include "core/settings.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr int MAX_OWN_HISTORY = 300;
constexpr qsizetype MAX_SHELL_FILE_LINES = 4000;
constexpr std::size_t MAX_SHELL_ENTRIES = 1500;

} // namespace

ShellHistory::ShellHistory(QString path, Settings& settings, QString homeDir)
    : m_path(std::move(path)), m_settings(settings),
      m_homeDir(homeDir.isEmpty() ? QDir::homePath() : std::move(homeDir)) {
    if (const auto loaded = JsonStore::load(m_path); loaded && loaded->isArray()) {
        const QJsonArray arr = loaded->toArray();
        m_own.reserve(arr.size());
        for (const QJsonValue& v : arr) {
            if (v.isString()) m_own.append(v.toString());
        }
    }
}

void ShellHistory::record(const QString& command) {
    QStringList updated;
    updated.reserve(std::min<qsizetype>(m_own.size() + 1, MAX_OWN_HISTORY));
    updated.append(command);
    for (const QString& existing : m_own) {
        if (existing == command) continue;
        updated.append(existing);
        if (updated.size() >= MAX_OWN_HISTORY) break;
    }
    m_own = std::move(updated);

    QJsonArray arr;
    for (const QString& cmd : m_own)
        arr.append(cmd);
    JsonStore::save(m_path, arr, true);
}

void ShellHistory::clear() {
    m_own.clear();
    JsonStore::save(m_path, QJsonArray{}, true);
}

QStringList ShellHistory::search(const QString& query, int limit) const {
    if (limit <= 0) return {};
    const QString q = fuzzy::fold(query.trimmed());
    std::set<QString> seen;
    QStringList out;
    out.reserve(limit);

    for (const QString& cmd : m_own) {
        if (!seen.insert(cmd).second) continue;
        if (!q.isEmpty() && !fuzzy::fold(cmd).contains(q)) continue;
        out.append(cmd);
        if (out.size() >= limit) return out;
    }

    for (const auto& [cmd, folded] : shellHistory()) {
        if (!seen.insert(cmd).second) continue;
        if (!q.isEmpty() && !folded.contains(q)) continue;
        out.append(cmd);
        if (out.size() >= limit) break;
    }
    return out;
}

const std::vector<std::pair<QString, QString>>& ShellHistory::shellHistory() const {
    static const std::vector<std::pair<QString, QString>> EMPTY;
    if (!m_settings.value(QStringLiteral("shellHistory")).toBool()) return EMPTY;
    if (m_shellLoaded) return m_shell;
    m_shellLoaded = true;

    QStringList lines;
    constexpr auto FILES = std::to_array<const char*>({".zsh_history", ".bash_history"});
    for (const char* name : FILES) {
        QFile file(m_homeDir + u'/' + QString::fromLatin1(name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QString content = QString::fromUtf8(file.readAll());
        const QStringList fileLines = content.split(u'\n');
        const qsizetype start = std::max<qsizetype>(0, fileLines.size() - MAX_SHELL_FILE_LINES);
        for (qsizetype i = start; i < fileLines.size(); ++i)
            lines.append(fileLines[i]);
    }

    std::set<QString> seen;
    m_shell.reserve(std::min<std::size_t>(static_cast<std::size_t>(lines.size()), MAX_SHELL_ENTRIES));
    for (qsizetype i = lines.size() - 1; i >= 0; --i) {
        QString cmd = lines[i];
        if (cmd.startsWith(QLatin1String(": "))) {
            const qsizetype semi = cmd.indexOf(u';');
            if (semi >= 0) cmd = cmd.mid(semi + 1);
        }
        cmd = cmd.trimmed();
        if (cmd.size() <= 1 || cmd.endsWith(u'\\')) continue;
        if (!seen.insert(cmd).second) continue;
        m_shell.emplace_back(cmd, fuzzy::fold(cmd));
        if (m_shell.size() >= MAX_SHELL_ENTRIES) break;
    }
    return m_shell;
}

} // namespace hello
