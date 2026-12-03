#include "features/process/ports_service.hpp"

#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>
#include <ranges>
#include <set>
#include <utility>

#include "core/launcher_model.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/desktop_actions.hpp"

namespace hello {

namespace {

constexpr auto CACHE_TTL = std::chrono::seconds(4);

QString stripBrackets(QString addr) {
    while (addr.startsWith(u'[') || addr.startsWith(u']'))
        addr.remove(0, 1);
    while (addr.endsWith(u'[') || addr.endsWith(u']'))
        addr.chop(1);
    return addr;
}

} // namespace

std::vector<PortEntry> parseSsOutput(QStringView output) {
    static const QRegularExpression PROC_RE(QStringLiteral(R"re(\("([^"]+)",pid=(\d+))re"));
    std::vector<PortEntry> entries;
    std::set<std::pair<int, int>> seen;

    for (const QString& line : output.toString().split(u'\n')) {
        const QStringList parts = line.simplified().split(u' ', Qt::SkipEmptyParts);
        if (parts.size() < 4) continue;
        const QString& local = parts[3];
        const qsizetype colon = local.lastIndexOf(u':');
        if (colon < 0) continue;

        bool portOk = false;
        const int port = local.mid(colon + 1).toInt(&portOk);
        if (!portOk || port <= 0) continue;

        QString command = QStringLiteral("?");
        int pid = 0;
        if (const QRegularExpressionMatch m = PROC_RE.match(line); m.hasMatch()) {
            command = m.captured(1);
            pid = m.captured(2).toInt();
        }
        if (!seen.insert({pid, port}).second) continue;

        entries.push_back(PortEntry{port, pid, command, stripBrackets(local.left(colon))});
    }

    std::ranges::stable_sort(entries, {}, &PortEntry::port);
    return entries;
}

PortsService::PortsService(LauncherModel& launcher, DesktopActions& desktop, ProcessService& processes,
                           QObject* parent)
    : QObject(parent), m_launcher(launcher), m_desktop(desktop), m_processes(processes) {}

PortsService::~PortsService() {
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(200);
    }
}

void PortsService::setEntriesForTest(std::vector<PortEntry> entries) {
    m_cache = std::move(entries);
    m_cachedAt = std::chrono::steady_clock::now();
    m_loading = false;
}

void PortsService::invalidate() {
    m_cache.reset();
    m_cachedAt.reset();
}

std::optional<std::vector<PortEntry>> PortsService::listening() {
    const auto now = std::chrono::steady_clock::now();
    if (m_cache && m_cachedAt && (now - *m_cachedAt) < CACHE_TTL) return m_cache;
    if (!m_loading) startLoad();
    return m_cache;
}

void PortsService::startLoad() {
    m_loading = true;
    auto* proc = new QProcess(this);
    m_proc = proc;
    connect(proc, &QProcess::finished, this, [this, proc](int, QProcess::ExitStatus) {
        m_cache = parseSsOutput(QString::fromUtf8(proc->readAllStandardOutput()));
        m_cachedAt = std::chrono::steady_clock::now();
        m_loading = false;
        proc->deleteLater();
        emit loaded();
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        m_cache = std::vector<PortEntry>{};
        m_cachedAt = std::chrono::steady_clock::now();
        m_loading = false;
        proc->deleteLater();
        emit loaded();
    });
    proc->start(QStringLiteral("ss"), {QStringLiteral("-ltnpH")});
}

std::vector<Item> PortsService::portItems(const QString& filter) {
    const std::optional<std::vector<PortEntry>> ports = listening();
    if (!ports) {
        Item loading;
        loading.id = QStringLiteral("ports.loading");
        loading.title = QStringLiteral("Recherche des ports ouverts…");
        loading.icon = Icon::symbol(QStringLiteral("hello-ports-symbolic"), QStringLiteral("#3584E4"));
        loading.kind = ItemKind::Port;
        loading.primary = Action{QStringLiteral("Patienter"), [] {}};
        return {std::move(loading)};
    }

    std::optional<int> wanted;
    const QString trimmed = filter.trimmed();
    if (!trimmed.isEmpty() && std::ranges::all_of(trimmed, [](QChar c) { return c.isDigit(); })) {
        wanted = trimmed.toInt();
    }

    std::vector<PortEntry> found;
    for (const PortEntry& e : *ports) {
        if (!wanted || e.port == *wanted) found.push_back(e);
    }

    if (found.empty()) {
        Item none;
        none.id = QStringLiteral("ports.none");
        none.title = wanted ? QStringLiteral("Rien n'écoute sur le port %1").arg(*wanted)
                            : QStringLiteral("Aucun port en écoute");
        none.icon = Icon::symbol(QStringLiteral("hello-ports-none-symbolic"));
        none.kind = ItemKind::Port;
        none.primary = Action{QStringLiteral("OK"), [] {}};
        return {std::move(none)};
    }

    std::vector<Item> out;
    out.reserve(found.size());
    for (const PortEntry& e : found) {
        auto makeStop = [this, e](bool force) {
            return [this, e, force] {
                const bool ok = e.pid > 0 && m_processes.killProcess(e.pid, force);
                if (!force) {
                    m_launcher.showFlash(ok ? QStringLiteral("Port %1 libéré").arg(e.port)
                                            : QStringLiteral("Impossible d'arrêter %1").arg(e.command));
                }
                invalidate();
                QTimer::singleShot(600, &m_launcher, &LauncherModel::refresh);
            };
        };

        const QString url = QStringLiteral("http://localhost:%1").arg(e.port);
        Item item;
        item.id = QStringLiteral("port:%1:%2").arg(e.pid).arg(e.port);
        item.title = QStringLiteral(":%1  ·  %2").arg(e.port).arg(e.command);
        item.subtitle = QStringLiteral("PID %1 · %2")
                            .arg(e.pid > 0 ? QString::number(e.pid) : QStringLiteral("?"), e.address);
        item.icon = Icon::symbol(QStringLiteral("hello-port-symbolic"), QStringLiteral("#3584E4"));
        item.kind = ItemKind::Port;
        item.accessory = QStringLiteral("Port");
        item.primary = Action{QStringLiteral("Ouvrir localhost"), [this, url] {
                                  emit m_launcher.requestHide(false);
                                  m_desktop.openUri(url);
                              }};
        item.secondary = Action{QStringLiteral("Arrêter le processus"), makeStop(false)};
        item.tertiary = Action{QStringLiteral("Forcer"), makeStop(true)};
        item.copyText = url;
        out.emplace_back(std::move(item));
    }
    return out;
}

} // namespace hello
