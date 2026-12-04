#include "features/process/process_service.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <algorithm>
#include <array>
#include <csignal>
#include <ranges>
#include <sys/stat.h>
#include <unistd.h>

#include "core/launcher_model.hpp"
#include "features/files/paths_utils.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr auto CACHE_TTL = std::chrono::seconds(3);
constexpr std::size_t MAX_RESULTS = 20;

std::vector<ProcessEntry> scanProc() {
    const pid_t me = ::getpid();
    const uid_t uid = ::getuid();
    std::vector<ProcessEntry> out;

    const QDir procDir(QStringLiteral("/proc"));
    for (const QString& name : procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = name.toInt(&ok);
        if (!ok || pid == me) continue;

        const QByteArray dirPath = QFile::encodeName(QStringLiteral("/proc/") + name);
        struct stat st{};
        if (::stat(dirPath.constData(), &st) != 0 || st.st_uid != uid) continue;

        QFile commFile(QStringLiteral("/proc/%1/comm").arg(pid));
        if (!commFile.open(QIODevice::ReadOnly)) continue;
        const QString comm = QString::fromUtf8(commFile.readAll()).trimmed();
        if (comm.isEmpty()) continue;

        QString exePath = comm;
        const QByteArray exeLink = QFile::encodeName(QStringLiteral("/proc/%1/exe").arg(pid));
        std::array<char, 4096> linkBuf{};
        const ssize_t len = ::readlink(exeLink.constData(), linkBuf.data(), linkBuf.size() - 1);
        if (len > 0) exePath = QFile::decodeName(QByteArray(linkBuf.data(), len));

        out.push_back(ProcessEntry{pid, comm, exePath});
    }
    return out;
}

} // namespace

ProcessService::ProcessService(LauncherModel& launcher, QObject* parent)
    : QObject(parent), m_launcher(launcher) {}

void ProcessService::setListProvider(std::function<std::vector<ProcessEntry>()> provider) {
    m_listProvider = std::move(provider);
    invalidate();
}

void ProcessService::setKillHandler(std::function<bool(int, bool)> handler) {
    m_killHandler = std::move(handler);
}

void ProcessService::invalidate() {
    m_cachedAt.reset();
}

std::vector<ProcessEntry> ProcessService::list() const {
    const auto now = std::chrono::steady_clock::now();
    if (m_cachedAt && (now - *m_cachedAt) < CACHE_TTL) return m_cache;
    m_cache = m_listProvider ? m_listProvider() : scanProc();
    m_cachedAt = now;
    return m_cache;
}

std::vector<ProcessEntry> ProcessService::search(const QString& query) const {
    const QString q = fuzzy::fold(query);
    std::vector<ProcessEntry> found;
    for (const ProcessEntry& p : list()) {
        if (q.isEmpty() || fuzzy::fold(p.name).contains(q)) found.push_back(p);
    }
    std::ranges::sort(found, [](const ProcessEntry& a, const ProcessEntry& b) {
        if (a.name.size() != b.name.size()) return a.name.size() < b.name.size();
        return a.name < b.name;
    });
    if (found.size() > MAX_RESULTS) found.resize(MAX_RESULTS);
    return found;
}

bool ProcessService::killProcess(int pid, bool force) {
    invalidate();
    if (m_killHandler) return m_killHandler(pid, force);
    return ::kill(static_cast<pid_t>(pid), force ? SIGKILL : SIGTERM) == 0;
}

std::vector<Item> ProcessService::processItems(const QString& query) {
    const std::vector<ProcessEntry> found = search(query);
    std::vector<Item> out;
    out.reserve(found.size());

    for (const ProcessEntry& p : found) {
        auto makeKill = [this, p](bool force) {
            return [this, p, force] {
                const bool ok = killProcess(p.pid, force);
                const QString verb = force ? QStringLiteral("tué") : QStringLiteral("terminé");
                m_launcher.showFlash(ok ? QStringLiteral("%1 %2").arg(p.name, verb)
                                        : QStringLiteral("Impossible d'arrêter %1").arg(p.name));
                QTimer::singleShot(500, &m_launcher, &LauncherModel::refresh);
            };
        };

        Item item;
        item.id = QStringLiteral("proc:%1").arg(p.pid);
        item.title = p.name;
        item.subtitle = QStringLiteral("PID %1 · %2").arg(p.pid).arg(files::abbreviatePath(p.path));
        item.icon = Icon::symbol(QStringLiteral("hello-process-symbolic"));
        item.kind = ItemKind::Process;
        item.accessory = QStringLiteral("Processus");
        item.primary = Action{QStringLiteral("Terminer"), makeKill(false)};
        item.secondary = Action{QStringLiteral("Forcer"), makeKill(true)};
        item.copyText = QString::number(p.pid);
        out.emplace_back(std::move(item));
    }
    return out;
}

} // namespace hello
