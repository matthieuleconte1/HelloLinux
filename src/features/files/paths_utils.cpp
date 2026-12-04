#include "features/files/paths_utils.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <algorithm>
#include <tuple>
#include <vector>

#include "search/fuzzy.hpp"

namespace hello::files {

namespace {

QString resolveHome(const QString& home) {
    return home.isEmpty() ? QDir::homePath() : home;
}

QString stripOuterQuotesAndAngles(QStringView text) {
    QStringView v = text.trimmed();
    const auto isWrap = [](QChar c) { return c == u'\'' || c == u'"' || c == u'<' || c == u'>'; };
    while (!v.isEmpty() && isWrap(v.front()))
        v = v.mid(1);
    while (!v.isEmpty() && isWrap(v.back()))
        v = v.left(v.size() - 1);
    return v.trimmed().toString();
}

} // namespace

QString expandPath(QStringView raw, const QString& home) {
    const QString baseHome = resolveHome(home);
    QString s = raw.trimmed().toString();
    if (s.size() >= 2 && (s.front() == u'"' || s.front() == u'\'') && s.back() == s.front()) {
        s = s.mid(1, s.size() - 2);
    }
    s.replace(QLatin1String("\\ "), QLatin1String(" "));
    if (s.isEmpty() || s == QLatin1String("~")) return QDir::cleanPath(baseHome);
    if (s.startsWith(QLatin1String("~/")))
        s = baseHome + s.mid(1);
    else if (!s.startsWith(u'/'))
        s = baseHome + u'/' + s;
    return QDir::cleanPath(s);
}

QString abbreviatePath(QStringView path, const QString& home) {
    const QString baseHome = QDir::cleanPath(resolveHome(home));
    if (path == baseHome) return QStringLiteral("~");
    if (path.startsWith(baseHome) && path.size() > baseHome.size() && path[baseHome.size()] == u'/')
        return QStringLiteral("~") + path.mid(baseHome.size()).toString();
    return path.toString();
}

bool isFolder(const QString& path) {
    return QFileInfo(path).isDir();
}

QStringList completions(QStringView raw, bool foldersOnly, int limit, const QString& home) {
    if (limit <= 0) return {};
    const QString trimmed = raw.trimmed().toString();
    const QString full = expandPath(trimmed, home);
    const bool listing = trimmed.isEmpty() || trimmed == QLatin1String("~") || trimmed.endsWith(u'/');
    const QString directory = listing ? full : QFileInfo(full).path();
    const QString partial = listing ? QString() : fuzzy::fold(QFileInfo(full).fileName());

    QDir dir(directory);
    if (!dir.exists()) return {};
    const QStringList names =
        dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);

    struct Match {
        int negRank;
        QString folded;
        QString path;
    };
    std::vector<Match> matches;
    matches.reserve(static_cast<std::size_t>(names.size()));

    for (const QString& name : names) {
        if (name.startsWith(u'.') && !partial.startsWith(u'.')) continue;
        const QString folded = fuzzy::fold(name);
        int rank = 0;
        if (partial.isEmpty()) {
            rank = 0;
        } else if (folded.startsWith(partial)) {
            rank = 2;
        } else if (folded.contains(partial)) {
            rank = 1;
        } else {
            continue;
        }
        const QString path =
            (directory == QLatin1String("/") ? QStringLiteral("/") : directory + u'/') + name;
        if (foldersOnly && !isFolder(path)) continue;
        matches.push_back({-rank, folded, path});
    }

    std::ranges::sort(matches, [](const Match& a, const Match& b) {
        return std::tie(a.negRank, a.folded, a.path) < std::tie(b.negRank, b.folded, b.path);
    });

    const std::size_t count = std::min(matches.size(), static_cast<std::size_t>(limit));
    QStringList out;
    out.reserve(static_cast<qsizetype>(count));
    for (std::size_t i = 0; i < count; ++i)
        out.append(matches[i].path);
    return out;
}

std::optional<QString> gitBranch(const QString& path) {
    QString gitDir = path + QStringLiteral("/.git");
    const QFileInfo info(gitDir);
    if (!info.exists()) return std::nullopt;

    if (info.isFile()) {
        QFile f(gitDir);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return std::nullopt;
        const QString content = QString::fromUtf8(f.readAll());
        const qsizetype idx = content.indexOf(QLatin1String("gitdir: "));
        if (idx < 0) return std::nullopt;
        gitDir = content.mid(idx + 8).trimmed();
        if (!gitDir.startsWith(u'/')) gitDir = QDir::cleanPath(path + u'/' + gitDir);
    }

    QFile headFile(gitDir + QStringLiteral("/HEAD"));
    if (!headFile.open(QIODevice::ReadOnly | QIODevice::Text)) return std::nullopt;
    const QString head = QString::fromUtf8(headFile.readAll()).trimmed();
    if (head.isEmpty()) return std::nullopt;
    if (head.startsWith(QLatin1String("ref: refs/heads/"))) return head.mid(16);
    return head.left(7);
}

std::optional<QString> fileUrlPath(QStringView text) {
    const QString link = stripOuterQuotesAndAngles(text);
    if (!link.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) return std::nullopt;
    const QUrl url(link);
    const QString path = url.path(QUrl::FullyDecoded);
    if (path.isEmpty()) return std::nullopt;
    return QDir::cleanPath(path);
}

} // namespace hello::files
