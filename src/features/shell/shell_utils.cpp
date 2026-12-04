#include "features/shell/shell_utils.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <algorithm>
#include <array>
#include <ranges>
#include <unistd.h>

#include "features/files/paths_utils.hpp"

namespace hello {

namespace {

constexpr auto BUILTINS = std::to_array<QLatin1StringView>({
    QLatin1StringView("cd"),     QLatin1StringView("echo"),  QLatin1StringView("export"),
    QLatin1StringView("source"), QLatin1StringView("alias"), QLatin1StringView("which"),
    QLatin1StringView("type"),   QLatin1StringView("print"), QLatin1StringView("eval"),
    QLatin1StringView("exec"),   QLatin1StringView("kill"),  QLatin1StringView("time"),
    QLatin1StringView("for"),    QLatin1StringView("while"), QLatin1StringView("if"),
    QLatin1StringView("pushd"),  QLatin1StringView("popd"),  QLatin1StringView("history"),
    QLatin1StringView("unset"),  QLatin1StringView("set"),
});

constexpr auto OPERATORS = std::to_array<QLatin1StringView>({
    QLatin1StringView("&&"),
    QLatin1StringView("||"),
    QLatin1StringView(";"),
    QLatin1StringView("|"),
    QLatin1StringView(">"),
    QLatin1StringView("<"),
    QLatin1StringView("`"),
    QLatin1StringView("$("),
});

bool isExecutableFile(const QString& path) {
    const QByteArray native = QFile::encodeName(path);
    return ::access(native.constData(), X_OK) == 0 && QFileInfo(path).isFile();
}

} // namespace

namespace shell_utils {

std::pair<QString, QString> splitFirst(QStringView s) {
    const qsizetype space = s.indexOf(u' ');
    if (space < 0) return {s.toString(), {}};
    return {s.left(space).toString(), s.mid(space + 1).trimmed().toString()};
}

bool hasOperators(QStringView s) {
    return std::ranges::any_of(OPERATORS, [s](QLatin1StringView op) { return s.contains(op); });
}

QString shellQuote(const QString& s) {
    if (s.isEmpty()) return QStringLiteral("''");
    const bool safe = std::ranges::all_of(s, [](QChar c) {
        const ushort u = c.unicode();
        return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' ||
               u == '@' || u == '%' || u == '+' || u == '=' || u == ':' || u == ',' || u == '.' || u == '/' ||
               u == '-';
    });
    if (safe) return s;
    QString quoted = s;
    quoted.replace(QStringLiteral("'"), QStringLiteral("'\"'\"'"));
    return u'\'' + quoted + u'\'';
}

QString shellJoin(const QStringList& words) {
    QStringList quoted;
    quoted.reserve(words.size());
    for (const QString& word : words)
        quoted.append(shellQuote(word));
    return quoted.join(u' ');
}

} // namespace shell_utils

ShellPathCache::ShellPathCache(QObject* parent) : QObject(parent) {
    const QString envPath = qEnvironmentVariable("PATH", QStringLiteral("/usr/bin:/bin"));
    m_pathDirs = envPath.split(u':', Qt::SkipEmptyParts);
    m_pathDirs.append(QDir::homePath() + QStringLiteral("/.local/bin"));
}

ShellPathCache::~ShellPathCache() {
    if (m_loadProc && m_loadProc->state() != QProcess::NotRunning) {
        m_loadProc->kill();
        m_loadProc->waitForFinished(200);
    }
}

void ShellPathCache::loadUserPathAsync(const QString& userShell) {
    if (userShell.isEmpty() || m_loadProc) return;
    auto* proc = new QProcess(this);
    m_loadProc = proc;
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    timer->setInterval(5000);
    connect(timer, &QTimer::timeout, proc, [proc] {
        proc->kill();
        proc->deleteLater();
    });
    connect(proc, &QProcess::finished, this, [this, proc](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        const QStringList lines = out.split(u'\n');
        const QString lastLine = lines.isEmpty() ? QString() : lines.last();
        if (lastLine.contains(u'/')) setPathDirs(lastLine.split(u':', Qt::SkipEmptyParts));
        proc->deleteLater();
    });
    connect(proc, &QProcess::errorOccurred, proc, [proc](QProcess::ProcessError) { proc->deleteLater(); });
    timer->start();
    proc->start(userShell,
                {QStringLiteral("-l"), QStringLiteral("-c"), QStringLiteral("printf \"%s\" \"$PATH\"")});
}

QString ShellPathCache::userPath() const {
    return m_pathDirs.join(u':');
}

void ShellPathCache::setPathDirs(QStringList dirs) {
    m_pathDirs = std::move(dirs);
    m_commandCache.clear();
}

bool ShellPathCache::isCommand(const QString& word) const {
    if (word.isEmpty()) return false;
    if (std::ranges::any_of(BUILTINS, [&word](QLatin1StringView b) { return word == b; })) return true;
    if (const auto it = m_commandCache.find(word); it != m_commandCache.end()) return it->second;

    bool found = false;
    if (word.contains(u'/')) {
        found = isExecutableFile(files::expandPath(word));
    } else {
        for (const QString& dir : m_pathDirs) {
            if (dir.isEmpty()) continue;
            const QString candidate = dir + u'/' + word;
            const QByteArray native = QFile::encodeName(candidate);
            if (::access(native.constData(), X_OK) == 0) {
                found = true;
                break;
            }
        }
    }
    m_commandCache[word] = found;
    return found;
}

} // namespace hello
