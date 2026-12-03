#include "features/uninstall/uninstall_mode.hpp"

#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <array>
#include <utility>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "search/app_index.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace uninstall {

namespace {

void defaultReveal(const QString& path) {
    const QFileInfo fi(path);
    const QString dir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    if (!dir.isEmpty()) QProcess::startDetached(QStringLiteral("xdg-open"), {dir});
}

// Comme desktop.run_in_terminal (2.1) : la commande dans le shell de l'utilisateur, puis un shell reste
// ouvert. Repli tant que src/system/desktop (tâche 2) n'est pas branché par setTerminalHandler.
void defaultRunInTerminal(const QStringList& command) {
    QString sh = QString::fromLocal8Bit(qgetenv("SHELL"));
    if (sh.isEmpty()) sh = QStandardPaths::findExecutable(QStringLiteral("bash"));
    QStringList quoted;
    quoted.reserve(command.size());
    for (const QString& part : command) {
        QString q = part;
        q.replace(u'\'', QStringLiteral("'\\''"));
        quoted.append(u'\'' + q + u'\'');
    }
    const QStringList argv{sh, QStringLiteral("-lic"),
                           quoted.join(u' ') + QStringLiteral("; exec ") + sh + QStringLiteral(" -l")};
    struct Term {
        const char* bin;
        const char* flag;
    };
    static constexpr auto TERMS = std::to_array<Term>({{"xdg-terminal-exec", nullptr},
                                                       {"konsole", "-e"},
                                                       {"gnome-terminal", "--"},
                                                       {"kitty", nullptr},
                                                       {"alacritty", "-e"},
                                                       {"foot", nullptr},
                                                       {"xterm", "-e"}});
    for (const Term& t : TERMS) {
        const QString bin = QStandardPaths::findExecutable(QString::fromLatin1(t.bin));
        if (bin.isEmpty()) continue;
        QStringList args;
        if (t.flag) args.append(QString::fromLatin1(t.flag));
        args.append(argv);
        if (QProcess::startDetached(bin, args)) return;
    }
}

} // namespace

UninstallController::UninstallController(AppIndex& apps, LauncherModel& launcher,
                                         std::shared_ptr<CommandRunner> runner,
                                         std::shared_ptr<FileTrasher> trasher, PlannerEnvironment env,
                                         QObject* parent)
    : QObject(parent), m_apps(apps), m_launcher(launcher), m_runner(std::move(runner)),
      m_trasher(std::move(trasher)), m_env(std::move(env)), m_revealHandler(defaultReveal),
      m_terminalHandler(defaultRunInTerminal), m_quitAppHandler([this](const App& app) {
          const QList<int> pids = m_apps.running().value(app.desktopId);
          if (!pids.isEmpty()) m_apps.quit(pids);
      }),
      m_now([] { return DoubleConfirmation::Clock::now(); }),
      m_alive(std::make_shared<std::atomic<bool>>(true)) {
    connect(&m_launcher, &LauncherModel::queryChanged, this, &UninstallController::resetConfirmation);
    connect(&m_launcher, &LauncherModel::modeChanged, this, [this] {
        resetConfirmation();
        if (m_launcher.mode() != QLatin1String("uninstallFiles")) {
            ++m_requestId;
            m_plan.reset();
            m_checked.clear();
        }
    });
}

UninstallController::~UninstallController() {
    m_alive->store(false);
    joinWorkers();
}

void UninstallController::startUninstall(const App& app) {
    m_confirm.reset();
    const std::uint64_t reqId = ++m_requestId;
    m_launcher.showFlash(QStringLiteral("Recherche des fichiers…"));

    if (!m_async) {
        Plan plan = Planner(*m_runner, m_env).plan(app, true);
        showPlan(std::move(plan), reqId);
        return;
    }

    pruneFinishedWorkers();
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto runner = m_runner;
    auto env = m_env;
    auto alive = m_alive;
    const QPointer<UninstallController> self(this);

    std::thread worker([runner, env, alive, self, app, reqId, done] {
        Plan plan = Planner(*runner, env).plan(app, false);
        if (alive->load() && self) {
            QMetaObject::invokeMethod(
                self,
                [self, plan = std::move(plan), reqId]() mutable {
                    if (self) self->showPlan(std::move(plan), reqId);
                },
                Qt::QueuedConnection);
        }
        done->store(true);
    });
    m_workers.push_back(Worker{std::move(worker), std::move(done)});
}

void UninstallController::showPlan(Plan plan, std::uint64_t requestId) {
    if (requestId != m_requestId) return;

    m_plan = std::move(plan);
    m_checked.clear();
    for (const Leftover& f : m_plan->files) {
        if (!f.keepByDefault) m_checked.insert(f.path);
    }
    m_confirm.reset();
    m_launcher.showFlash(QString());

    if (m_launcher.mode() != QLatin1String("uninstallFiles")) {
        m_launcher.enter(QStringLiteral("uninstallFiles"));
    }
    emit planChanged();

    if (!m_async) return;

    std::vector<QString> toMeasure;
    toMeasure.reserve(m_plan->files.size());
    for (const Leftover& f : m_plan->files) {
        if (!f.size.has_value()) toMeasure.push_back(f.path);
    }
    if (toMeasure.empty()) return;

    pruneFinishedWorkers();
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto alive = m_alive;
    const QPointer<UninstallController> self(this);

    std::thread worker([paths = std::move(toMeasure), alive, self, requestId, done] {
        for (const QString& path : paths) {
            if (!alive->load()) break;
            const std::uint64_t bytes = Planner::measureSize(path);
            if (!alive->load() || !self) break;
            QMetaObject::invokeMethod(
                self,
                [self, path, bytes, requestId] {
                    if (!self || self->m_requestId != requestId || !self->m_plan) return;
                    for (Leftover& f : self->m_plan->files) {
                        if (f.path == path) {
                            f.size = bytes;
                            break;
                        }
                    }
                    if (self->m_launcher.mode() == QLatin1String("uninstallFiles")) emit self->planChanged();
                },
                Qt::QueuedConnection);
        }
        done->store(true);
    });
    m_workers.push_back(Worker{std::move(worker), std::move(done)});
}

void UninstallController::togglePath(const QString& path) {
    m_confirm.reset();
    if (m_checked.contains(path))
        m_checked.erase(path);
    else
        m_checked.insert(path);
    emit planChanged();
}

void UninstallController::toggleAll() {
    if (!m_plan) return;
    m_confirm.reset();

    const bool allChecked =
        std::ranges::all_of(m_plan->files, [this](const Leftover& f) { return m_checked.contains(f.path); });
    if (allChecked) {
        m_checked.clear();
    } else {
        for (const Leftover& f : m_plan->files)
            m_checked.insert(f.path);
    }
    emit planChanged();
}

void UninstallController::revealPath(const QString& path) {
    if (m_revealHandler) m_revealHandler(path);
}

void UninstallController::resetConfirmation() {
    m_confirm.reset();
}

void UninstallController::requestPerformUninstall() {
    if (!m_plan || m_uninstalling) return;

    const bool anyChecked =
        std::ranges::any_of(m_plan->files, [this](const Leftover& f) { return m_checked.contains(f.path); });
    if (!anyChecked) {
        m_launcher.showFlash(QStringLiteral("Rien de coché"));
        return;
    }

    const QString actionKey = QStringLiteral("uninstall:") + m_plan->app.id;
    const auto now = m_now ? m_now() : DoubleConfirmation::Clock::now();
    if (!m_confirm.press(actionKey, now)) {
        m_launcher.showFlash(QStringLiteral("Encore Ctrl ↵ pour désinstaller %1").arg(m_plan->app.name));
        return;
    }

    m_uninstalling = true;
    if (m_quitAppHandler) m_quitAppHandler(m_plan->app);

    const Plan plan = *m_plan;
    const std::set<QString> selected = m_checked;

    if (!m_async) {
        const ExecutionResult result = Executor(*m_runner, *m_trasher).execute(plan, selected);
        finishUninstall(plan.app.name, result);
        return;
    }

    pruneFinishedWorkers();
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto runner = m_runner;
    auto trasher = m_trasher;
    auto alive = m_alive;
    const QPointer<UninstallController> self(this);

    std::thread worker([plan, selected, runner, trasher, alive, self, done] {
        const ExecutionResult result = Executor(*runner, *trasher).execute(plan, selected);
        if (alive->load() && self) {
            QMetaObject::invokeMethod(
                self,
                [self, name = plan.app.name, result] {
                    if (self) self->finishUninstall(name, result);
                },
                Qt::QueuedConnection);
        }
        done->store(true);
    });
    m_workers.push_back(Worker{std::move(worker), std::move(done)});
}

void UninstallController::finishUninstall(const QString& appName, const ExecutionResult& result) {
    m_apps.refresh();
    m_uninstalling = false;
    m_plan.reset();
    m_checked.clear();
    m_confirm.reset();
    ++m_requestId;
    m_launcher.resetToRoot();

    if (!result.terminalCommand.isEmpty()) {
        // Paquet du système : Hello s'efface, le terminal demande le mot de passe et montre ce qui part.
        emit m_launcher.requestHide(false);
        if (m_terminalHandler) m_terminalHandler(result.terminalCommand);
    }

    if (!result.ok()) {
        m_launcher.showFlash(
            QStringLiteral("%1 élément(s) n'ont pas pu être supprimés").arg(result.failureCount()));
    } else {
        m_launcher.showFlash(QStringLiteral("%1 désinstallée — %2 élément(s), %3 à la corbeille")
                                 .arg(appName)
                                 .arg(result.done)
                                 .arg(Planner::formatSize(result.totalBytes)));
    }
}

void UninstallController::pruneFinishedWorkers() {
    auto it = m_workers.begin();
    while (it != m_workers.end()) {
        if (it->done->load()) {
            if (it->thread.joinable()) it->thread.join();
            it = m_workers.erase(it);
        } else {
            ++it;
        }
    }
}

void UninstallController::joinWorkers() {
    for (Worker& w : m_workers) {
        if (w.thread.joinable()) w.thread.join();
    }
    m_workers.clear();
}

UninstallPickerMode::UninstallPickerMode(AppIndex& apps, UninstallController& controller, QObject* parent)
    : Mode(parent), m_apps(apps), m_controller(controller) {
    connect(&m_apps, &AppIndex::appsChanged, this, &Mode::itemsChanged);
}

std::vector<Item> UninstallPickerMode::items(const QString& query) {
    const QString q = fuzzy::fold(query.trimmed());
    std::vector<std::pair<int, const App*>> found;
    found.reserve(m_apps.apps().size());
    for (const App& app : m_apps.apps()) {
        const std::optional<int> s = q.isEmpty() ? std::optional<int>{0} : app.score(q);
        if (s) found.emplace_back(*s, &app);
    }
    std::ranges::stable_sort(found, std::greater{}, &std::pair<int, const App*>::first);

    std::vector<Item> out;
    out.reserve(found.size());
    for (const auto& [score, appPtr] : found) {
        const App& app = *appPtr;
        Item item;
        item.id = app.id;
        item.title = app.name;
        item.subtitle = app.detail.isEmpty() ? app.desktopId : app.detail;
        item.icon = Icon::theme(app.icon);
        item.kind = ItemKind::App;
        item.primary = Action{QStringLiteral("Choisir"), [this, app] { m_controller.startUninstall(app); }};
        out.emplace_back(std::move(item));
    }
    return out;
}

UninstallFilesMode::UninstallFilesMode(UninstallController& controller, QObject* parent)
    : Mode(parent), m_controller(controller) {
    connect(&m_controller, &UninstallController::planChanged, this, &Mode::itemsChanged);
}

std::vector<Item> UninstallFilesMode::items(const QString& query) {
    const std::optional<Plan>& planOpt = m_controller.currentPlan();
    if (!planOpt) return {};
    const Plan& plan = *planOpt;

    const QString q = fuzzy::fold(query.trimmed());
    const std::set<QString>& checked = m_controller.checkedPaths();

    std::size_t checkedCount = 0;
    std::uint64_t totalBytes = 0;
    for (const Leftover& f : plan.files) {
        if (checked.contains(f.path)) {
            ++checkedCount;
            totalBytes += f.size.value_or(0);
        }
    }

    const QString trashTitle =
        QStringLiteral("Désinstaller (%1 · %2)").arg(checkedCount).arg(Planner::formatSize(totalBytes));
    const QString& homeDir = m_controller.environment().homeDir;

    std::vector<Item> out;
    out.reserve(plan.files.size());
    for (const Leftover& f : plan.files) {
        if (!q.isEmpty() && !fuzzy::fold(f.path + u' ' + f.kind).contains(q)) continue;

        const bool isChecked = checked.contains(f.path);
        const bool isApp = (f.kind == QLatin1String("Application"));
        const QFileInfo fi(f.path);

        Item item;
        item.id = QStringLiteral("rm:") + f.path;
        item.section = isApp ? QStringLiteral("%1 · %2").arg(plan.app.name, plan.sourceLabel())
                             : QStringLiteral("Fichiers associés");
        item.title = isApp ? plan.app.name : fi.fileName();
        if (isApp && !plan.displayCommand.isEmpty()) {
            item.subtitle = f.kind + QStringLiteral(" · ") + plan.displayCommand;
        } else {
            item.subtitle = f.kind + QStringLiteral(" · ") + Planner::abbreviatePath(f.path, homeDir);
        }
        item.icon = isApp ? Icon::theme(plan.app.icon) : Icon{Icon::File, f.path, {}};
        item.kind = isApp ? ItemKind::App : (fi.isDir() ? ItemKind::Folder : ItemKind::File);
        item.accessory = Planner::formatSize(f.size);
        item.checked = isChecked;
        item.primary = Action{isChecked ? QStringLiteral("Garder") : QStringLiteral("Supprimer"),
                              [this, path = f.path] { m_controller.togglePath(path); }};
        item.secondary = Action{trashTitle, [this] { m_controller.requestPerformUninstall(); }};
        item.tertiary = Action{QStringLiteral("Afficher dans le dossier"),
                               [this, path = f.path] { m_controller.revealPath(path); }};
        out.emplace_back(std::move(item));
    }
    return out;
}

bool UninstallFilesMode::onComplete() {
    m_controller.toggleAll();
    return true;
}

} // namespace uninstall

void registerUninstall(ApplicationContext& ctx) {
    auto& apps = ctx.service<AppIndex>();
    auto& launcher = ctx.launcher();
    auto& registries = ctx.registries();

    auto runner = std::make_shared<uninstall::SystemCommandRunner>();
    auto trasher = std::make_shared<uninstall::SystemFileTrasher>();
    auto& controller = ctx.addService(std::make_unique<uninstall::UninstallController>(
        apps, launcher, std::move(runner), std::move(trasher)));

    registries.addMode(new uninstall::UninstallPickerMode(apps, controller));
    registries.addMode(new uninstall::UninstallFilesMode(controller));

    apps.setUninstallHandler([&controller](const App& app) { controller.startUninstall(app); });

    registries.addCommand(Command{
        .id = QStringLiteral("cmd.uninstall"),
        .title = QStringLiteral("Désinstaller une application"),
        .subtitle = QStringLiteral("Supprime l'app et les fichiers de votre choix"),
        .keywords = QStringLiteral("uninstall desinstaller supprimer app cleaner corbeille"),
        .icon = Icon::symbol(QStringLiteral("hello-trash-symbolic"), QStringLiteral("#E01B24")),
        .action = [&launcher] { launcher.enter(QStringLiteral("uninstall")); },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
