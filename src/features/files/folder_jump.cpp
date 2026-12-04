#include "features/files/folder_jump.hpp"

#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <map>
#include <ranges>

#include "core/settings.hpp"
#include "features/files/paths_utils.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

FolderJump::FolderJump(Usage& usage, Settings& settings, QObject* parent)
    : QObject(parent), m_usage(usage), m_settings(settings) {}

FolderJump::~FolderJump() {
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(200);
    }
}

std::vector<std::pair<QString, double>> FolderJump::parseZoxideOutput(QStringView output) {
    std::vector<std::pair<QString, double>> entries;
    const QString text = output.toString();
    for (const QString& rawLine : text.split(u'\n', Qt::SkipEmptyParts)) {
        const QString line = rawLine.trimmed();
        const qsizetype sep = line.indexOf(u' ');
        if (sep < 0) continue;
        bool ok = false;
        const double z = line.left(sep).toDouble(&ok);
        if (!ok) continue;
        const QString path = line.mid(sep + 1).trimmed();
        if (!path.isEmpty()) entries.emplace_back(path, z);
    }
    return entries;
}

void FolderJump::setZoxideEntries(std::vector<std::pair<QString, double>> entries) {
    m_zoxide = std::move(entries);
    m_zoxideLoaded = true;
    m_loading = false;
}

const std::vector<std::pair<QString, double>>& FolderJump::zoxideEntries() {
    static const std::vector<std::pair<QString, double>> EMPTY;
    if (m_zoxideLoaded) return m_zoxide;
    if (m_loading || !m_settings.value(QStringLiteral("useZoxide")).toBool()) return EMPTY;
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("zoxide"));
    if (bin.isEmpty()) {
        m_zoxideLoaded = true;
        return m_zoxide;
    }

    m_loading = true;
    auto* proc = new QProcess(this);
    m_proc = proc;
    connect(proc, &QProcess::finished, this, [this, proc](int, QProcess::ExitStatus) {
        m_zoxide = parseZoxideOutput(QString::fromUtf8(proc->readAllStandardOutput()));
        m_zoxideLoaded = true;
        m_loading = false;
        proc->deleteLater();
        emit loaded();
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        m_zoxideLoaded = true;
        m_loading = false;
        proc->deleteLater();
    });
    proc->start(bin, {QStringLiteral("query"), QStringLiteral("--list"), QStringLiteral("--score")});
    return EMPTY;
}

QStringList FolderJump::candidates(const QString& query, int limit) {
    if (limit <= 0) return {};
    const QString q = fuzzy::fold(query.trimmed());
    if (q.isEmpty()) return {};

    std::map<QString, int> scored;
    for (const QString& itemId : m_usage.ids()) {
        if (!itemId.startsWith(QLatin1String("path:"))) continue;
        const QString path = itemId.mid(5);
        if (const auto s = fuzzy::score(q, fuzzy::fold(QFileInfo(path).fileName()))) {
            const int total = *s + m_usage.boost(itemId, q);
            auto [it, inserted] = scored.try_emplace(path, total);
            if (!inserted) it->second = std::max(it->second, total);
        }
    }

    for (const auto& [path, z] : zoxideEntries()) {
        if (const auto s = fuzzy::score(q, fuzzy::fold(QFileInfo(path).fileName()))) {
            const int total = *s + std::min(200, static_cast<int>(z * 2.0));
            auto [it, inserted] = scored.try_emplace(path, total);
            if (!inserted) it->second = std::max(it->second, total);
        }
    }

    std::vector<std::pair<int, QString>> ordered;
    ordered.reserve(scored.size());
    for (const auto& [path, s] : scored)
        ordered.emplace_back(s, path);
    std::ranges::stable_sort(ordered, [](const auto& a, const auto& b) { return a.first > b.first; });

    QStringList out;
    out.reserve(limit);
    for (const auto& [_, path] : ordered) {
        if (!files::isFolder(path)) continue;
        out.append(path);
        if (out.size() >= limit) break;
    }
    return out;
}

} // namespace hello
