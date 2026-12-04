#include "features/shell/output_host.hpp"

#include <algorithm>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_run.hpp"
#include "features/shell/shell_utils.hpp"

namespace hello {

namespace {

constexpr int ELAPSED_TICK_MS = 200;

} // namespace

OutputHost::OutputHost(LauncherModel& launcher, Settings& settings, DesktopActions& desktop,
                       ShellHistory& history, ShellPathCache& pathCache, QObject* parent)
    : QObject(parent), m_launcher(launcher), m_settings(settings), m_desktop(desktop), m_history(history),
      m_pathCache(pathCache) {
    m_elapsedTimer.setInterval(ELAPSED_TICK_MS);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &OutputHost::changed);
}

OutputHost::~OutputHost() {
    m_elapsedTimer.stop();
    if (m_run) {
        m_run->cancel();
        m_run = nullptr;
    }
    for (ShellRun* r : m_silentRuns)
        r->cancel();
    m_silentRuns.clear();
}

void OutputHost::startRun(const QString& command, int columns) {
    m_history.record(command);
    if (m_run) {
        m_run->disconnect(this);
        m_run->cancel();
        m_run->deleteLater();
        m_run = nullptr;
    }

    const bool interactive = m_settings.value(QStringLiteral("shellInteractive")).toBool();
    auto* run = new ShellRun(command, m_desktop.userShell(), m_pathCache.userPath(), interactive,
                             std::max(60, columns), this);
    m_run = run;
    if (m_launcher.mode() != QLatin1String("output")) m_launcher.enter(QStringLiteral("output"));

    connect(run, &ShellRun::updated, this, &OutputHost::changed);
    connect(run, &ShellRun::finished, this, [this, run](int) {
        if (m_run == run) m_elapsedTimer.stop();
        emit changed();
    });

    m_elapsedTimer.start();
    run->start();
    emit changed();
}

void OutputHost::runSilently(const QString& command, const QString& name) {
    m_history.record(command);
    const bool interactive = m_settings.value(QStringLiteral("shellInteractive")).toBool();
    auto* run = new ShellRun(command, m_desktop.userShell(), m_pathCache.userPath(), interactive, 100, this);
    m_silentRuns.push_back(run);

    connect(run, &ShellRun::finished, this, [this, run, name](int status) {
        std::erase(m_silentRuns, run);
        m_launcher.showFlash(status == 0 ? QStringLiteral("✓ %1 terminé").arg(name)
                                         : QStringLiteral("✗ %1 : code %2").arg(name).arg(status));
        run->deleteLater();
    });

    run->start();
    m_launcher.showFlash(QStringLiteral("%1…").arg(name));
}

void OutputHost::cancel() {
    if (m_run && m_run->running()) m_run->cancel();
}

void OutputHost::rerun() {
    if (m_run && !m_run->running()) startRun(m_run->command());
}

void OutputHost::openInTerminal() {
    if (!m_run) return;
    const QString cmd = m_run->command();
    emit m_launcher.requestHide(false);
    m_desktop.runInTerminal(cmd);
}

void OutputHost::copyOutput() {
    if (!m_run) return;
    emit m_launcher.copyRequested(m_run->output());
    m_launcher.showFlash(QStringLiteral("Sortie copiée"));
}

QString OutputHost::command() const {
    return m_run ? m_run->command() : QString();
}

QString OutputHost::richText() const {
    return m_run ? m_run->buffer().toRichText() : QString();
}

QString OutputHost::plainText() const {
    return m_run ? m_run->output() : QString();
}

bool OutputHost::running() const {
    return m_run && m_run->running();
}

bool OutputHost::finished() const {
    return m_run && !m_run->running() && m_run->status().has_value();
}

bool OutputHost::succeeded() const {
    return m_run && m_run->status().has_value() && *m_run->status() == 0;
}

int OutputHost::exitStatus() const {
    return (m_run && m_run->status()) ? *m_run->status() : 0;
}

QString OutputHost::elapsed() const {
    return m_run ? m_run->elapsed() : QString();
}

bool OutputHost::isEmpty() const {
    return !m_run || m_run->buffer().isEmpty();
}

int OutputHost::version() const {
    return m_run ? m_run->buffer().version() : 0;
}

OutputMode::OutputMode(OutputHost& host, QObject* parent) : Mode(parent), m_host(host) {}

QUrl OutputMode::view() const {
    return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/OutputView.qml"));
}

bool OutputMode::handleActivate(const QString& kind) {
    if (!m_host.currentRun()) return true;
    if (kind == QLatin1String("secondary")) {
        m_host.openInTerminal();
    } else {
        m_host.copyOutput();
    }
    return true;
}

bool OutputMode::handleBack() {
    if (m_host.running()) {
        m_host.cancel();
        return true;
    }
    return false;
}

bool OutputMode::handleKey(int key, int modifiers) {
    // Comme la 2.1 : Ctrl C arrête la commande en cours, Ctrl R la relance une fois finie.
    const auto mods =
        Qt::KeyboardModifiers(modifiers) & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    if (mods != Qt::ControlModifier) return false;
    if (key == Qt::Key_C && m_host.running()) {
        m_host.cancel();
        return true;
    }
    if (key == Qt::Key_R && !m_host.running() && m_host.finished()) {
        m_host.rerun();
        return true;
    }
    return false;
}

void OutputMode::onLeave() {
    if (m_host.running()) m_host.cancel();
}

} // namespace hello
