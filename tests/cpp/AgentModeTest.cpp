#include <QFile>
#include <QImage>
#include <QMimeData>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "agent/agent_mode.hpp"
#include "agent/agent_run.hpp"
#include "agent/chat_store.hpp"
#include "agent/engines.hpp"
#include "core/application_context.hpp"
#include "core/item_model.hpp"
#include "features/grid/apps_mode.hpp"
#include "register.hpp"
#include "search/register_search.hpp"
#include "style/style_service.hpp"
#include "system/register_system.hpp"
#include "system/updater.hpp"
#include "system/window_controller.hpp"
#include "text/markdown_view.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;
using namespace hello::agent;

namespace {

class FakeDesktop : public AgentDesktop {
public:
    void runInTerminal(const QString& command, const QString&) override { terminal.append(command); }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    void openPath(const QString& path) override { opened.append(path); }
    void copy(const QString& text) override { copied.append(text); }
    void pickFiles(const QString&, std::function<void(std::vector<Attachment>)> done) override {
        pendingPick = std::move(done);
    }
    void captureScreen(std::function<void(std::vector<Attachment>)> done) override {
        pendingCapture = std::move(done);
    }
    QStringList terminal, opened, copied;
    std::function<void(std::vector<Attachment>)> pendingPick;
    std::function<void(std::vector<Attachment>)> pendingCapture;
};

class FakeNotifier : public Notifier {
public:
    void notify(const QString& title, const QString& body, std::function<void()> activated) override {
        sent.append(title + QStringLiteral(" | ") + body);
        lastActivated = std::move(activated);
    }
    QStringList sent;
    std::function<void()> lastActivated;
};

// Un résultat ordinaire de la recherche, pour les requêtes qui contiennent « app ».
class OneResult : public RootSource {
public:
    Placement placement() const override { return Placement::Scored; }
    void collect(const RootQuery& query, std::vector<Scored>& out) override {
        if (!query.folded.contains(QStringLiteral("app"))) return;
        out.push_back({100, [] {
                           Item item;
                           item.id = QStringLiteral("result");
                           item.title = QStringLiteral("Résultat");
                           return item;
                       }});
    }
};

QStringList ids(const LauncherModel& model) {
    QStringList out;
    for (int i = 0; i < model.items()->rowCount(); ++i)
        out << model.items()->at(i)->id;
    return out;
}

QStringList titles(const std::vector<Item>& items) {
    QStringList out;
    for (const Item& item : items)
        out << item.title;
    return out;
}

} // namespace

class AgentModeTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<ApplicationContext> m_ctx;
    FakeDesktop* m_desktop = nullptr;
    FakeNotifier* m_notifier = nullptr;
    AgentService* m_agent = nullptr;
    int m_case = 0;

    LauncherModel& launcher() { return m_ctx->launcher(); }

private slots:
    void initTestCase() {
        qputenv("XDG_CONFIG_HOME", m_dir.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", m_dir.filePath(QStringLiteral("data")).toUtf8());
    }

    void init() {
        QFile::remove(m_dir.filePath(QStringLiteral("data/hello/chats.json")));
        // Des réglages neufs pour chaque cas.
        m_ctx = std::make_unique<ApplicationContext>(
            m_dir.filePath(QStringLiteral("settings-%1.json").arg(++m_case)));
        m_ctx->registries().addRootSource(std::make_unique<OneResult>());
        auto desktop = std::make_unique<FakeDesktop>();
        auto notifier = std::make_unique<FakeNotifier>();
        m_desktop = desktop.get();
        m_notifier = notifier.get();
        m_agent = &registerAgentWith(*m_ctx, AgentSetup{std::move(desktop), std::move(notifier), false});
        // Comme tests/test_agent.py:SlashTests : seul Claude Code est « installé ».
        m_agent->catalog().setBinary(QStringLiteral("claude"), QStringLiteral("/bin/true"));
        launcher().refresh();
    }

    void cleanup() { m_ctx.reset(); }

    // tests/test_agent.py:SlashTests
    void prefixListsMatchingCommands() {
        // « /re » : resume, retry, et work par son alias « recherche » (comme sur Mac).
        QCOMPARE(titles(m_agent->slashItems(QStringLiteral("/re"))),
                 (QStringList{"/resume <recherche>", "/work <demande>", "/retry"}));
        QVERIFY(titles(m_agent->slashItems(QStringLiteral("/"))).contains(QStringLiteral("/help")));
        // Alias : « /search » mène à /work.
        QCOMPARE(titles(m_agent->slashItems(QStringLiteral("/sea"))), QStringList{"/work <demande>"});
    }

    void argumentKeepsOnlyExactCommand() {
        QCOMPARE(titles(m_agent->slashItems(QStringLiteral("/code un script"))),
                 QStringList{"/code un script"});
        // Un chemin n'est pas une commande.
        QVERIFY(m_agent->slashItems(QStringLiteral("/home/moi truc")).empty());
    }

    void missingArgumentCompletesInsteadOfRunning() {
        const Item item = m_agent->slashItems(QStringLiteral("/work"))[0];
        item.primary.run();
        QCOMPARE(launcher().query(), QStringLiteral("/work "));
    }

    void rootShowsSlashBeforePaths() {
        launcher().setQuery(QStringLiteral("/new"));
        QCOMPARE(launcher().items()->at(0)->id, QStringLiteral("slash:new"));
        QCOMPARE(launcher().items()->at(0)->kind, ItemKind::Agent);
    }

    void escapeTwiceLeavesAnswer() {
        auto conversation = std::make_shared<Conversation>();
        conversation->turns.emplace_back(newTurn(1, QStringLiteral("q"), QStringLiteral("r"),
                                                 QStringLiteral("answer"), {}, {}, std::nullopt,
                                                 QStringLiteral("hermes")));
        m_agent->openConversation(conversation);
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        launcher().setQuery(QStringLiteral("question de suite"));
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QCOMPARE(launcher().query(), QString());
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QCOMPARE(launcher().flash(), QStringLiteral("Encore Échap pour revenir à la recherche"));
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
    }

    void escapeTwiceStopsAThinkingRun() {
        QTemporaryDir bin;
        const QString path = bin.filePath(QStringLiteral("claude"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\nexec sleep 30\n");
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (int level : {1, 2, 3})
            setEngine(m_ctx->settings(), level, QStringLiteral("claude"));
        m_agent->catalog().setBinary(QStringLiteral("claude"), path);
        m_agent->startAgent(QStringLiteral("long"), 2);
        QVERIFY(m_agent->run() && m_agent->run()->isThinking());
        // Une saisie pendant que l'IA travaille : Retour arrière ne quitte pas.
        QVERIFY(launcher().handleKey(Qt::Key_Backspace, 0, false));
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().flash(), QStringLiteral("Encore Échap pour arrêter · Ctrl W pour masquer"));
        QVERIFY(m_agent->run()->isThinking());
        // Une touche répétée ne compte pas comme une seconde pression.
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, true));
        QVERIFY(m_agent->run()->isThinking());
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QTRY_VERIFY_WITH_TIMEOUT(!m_agent->run()->isThinking(), 5000);
        QCOMPARE(m_agent->run()->text(), QStringLiteral("Annulé."));
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
    }

    // Règle de model.py:_root_items : l'IA en tête si rien ne correspond ou pour une vraie phrase.
    void agentItemPlacement() {
        launcher().setQuery(QStringLiteral("zzz"));
        QCOMPARE(ids(launcher()), QStringList{"agent1:zzz"});
        launcher().setQuery(QStringLiteral("app"));
        QCOMPARE(ids(launcher()), (QStringList{"result", "agent1:app"}));
        launcher().setQuery(QStringLiteral("quelle app pour les pdf"));
        QCOMPARE(ids(launcher()), (QStringList{"agent1:quelle app pour les pdf", "result"}));
        launcher().setQuery(QStringLiteral("> app un deux trois"));
        QCOMPARE(ids(launcher()).last(), QStringLiteral("agent1:> app un deux trois"));
        const Item* agent = launcher().items()->at(launcher().items()->rowCount() - 1);
        QCOMPARE(agent->kind, ItemKind::Agent);
        QCOMPARE(agent->title, QStringLiteral("Demander à Hermes : > app un deux trois"));
        QCOMPARE(agent->accessory, std::optional<QString>(QStringLiteral("Niveau 1")));
    }

    void questionMarksChooseTheLevel() {
        launcher().setQuery(QStringLiteral("?? météo"));
        QCOMPARE(ids(launcher()), QStringList{"agent2:météo"});
        QCOMPARE(launcher().items()->at(0)->title, QStringLiteral("Recherche & Action : météo"));
        launcher().setQuery(QStringLiteral("??? app"));
        QCOMPARE(ids(launcher()), QStringList{"agent3:app"});
        QCOMPARE(launcher().items()->at(0)->title, QStringLiteral("Code : app"));
        QCOMPARE(launcher().items()->at(0)->primary.title, QStringLiteral("Code"));
        launcher().setQuery(QStringLiteral("?"));
        QCOMPARE(ids(launcher()), QStringList{"agent.hint"});
        QCOMPARE(launcher().items()->at(0)->title, QStringLiteral("Demande n'importe quoi à Hermes"));
    }

    void disabledAgentStaysOut() {
        m_ctx->settings().setValue(QStringLiteral("agentEnabled"), false);
        launcher().setQuery(QStringLiteral("zzz"));
        QVERIFY(ids(launcher()).isEmpty());
        launcher().setQuery(QStringLiteral("? bonjour"));
        QVERIFY(ids(launcher()).isEmpty());
    }

    void attachmentsGoToTheAgent() {
        const QString file = m_dir.filePath(QStringLiteral("notes.txt"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(m_agent->dropFiles({file}));
        launcher().setQuery(QString());
        QCOMPARE(ids(launcher()), QStringList{"agent.attachments"});
        QCOMPARE(launcher().items()->at(0)->title,
                 QStringLiteral("Demander à Hermes d'analyser « notes.txt »"));
        launcher().setQuery(QStringLiteral("app"));
        QCOMPARE(ids(launcher()), QStringList{"agent1:app"});
        // Retour arrière dans un champ vide retire la dernière pièce jointe.
        launcher().setQuery(QString());
        QVERIFY(launcher().handleKey(Qt::Key_Backspace, 0, false));
        QVERIFY(m_agent->attachments().empty());
        QVERIFY(!launcher().handleKey(Qt::Key_Backspace, 0, false));
    }

    void conversationsAreListed() {
        auto conversation = std::make_shared<Conversation>();
        conversation->turns.emplace_back(newTurn(2, QStringLiteral("météo"), QStringLiteral("Il pleut\nfort"),
                                                 QStringLiteral("answer"), {}, {}, QStringLiteral("s1"),
                                                 QStringLiteral("claude")));
        m_agent->chats().save(conversation);
        launcher().setQuery(QStringLiteral("?"));
        QCOMPARE(ids(launcher()), (QStringList{"agent.hint", "chat:" + conversation->id}));
        launcher().enter(QStringLiteral("chats"));
        QCOMPARE(ids(launcher()), QStringList{"chat:" + conversation->id});
        const Item* item = launcher().items()->at(0);
        QCOMPARE(item->title, QStringLiteral("météo"));
        QCOMPARE(item->subtitle, std::optional<QString>(QStringLiteral("à l'instant · Il pleut fort")));
        QCOMPARE(item->secondary->title, QStringLiteral("Continuer dans le terminal"));
        launcher().setQuery(QStringLiteral("rien de tel"));
        QVERIFY(ids(launcher()).isEmpty());
        launcher().setQuery(QString());
        launcher().activate(QStringLiteral("primary"));
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QCOMPARE(m_agent->run()->request(), QStringLiteral("météo"));
    }

    void copyAndDeleteTheConversation() {
        auto conversation = std::make_shared<Conversation>();
        conversation->turns.emplace_back(newTurn(1, QStringLiteral("q"), QStringLiteral("la réponse"),
                                                 QStringLiteral("answer"), {}, {}, std::nullopt,
                                                 QStringLiteral("hermes")));
        m_agent->chats().save(conversation);
        m_agent->copyLastAnswer();
        QCOMPARE(m_desktop->copied, QStringList{"la réponse"});
        QCOMPARE(launcher().flash(), QStringLiteral("Réponse copiée"));
        m_agent->openConversation(conversation);
        m_agent->deleteCurrentConversation();
        QVERIFY(m_agent->chats().conversations().empty());
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
        QCOMPARE(launcher().flash(), QStringLiteral("Conversation supprimée"));
        m_agent->copyLastAnswer();
        QCOMPARE(launcher().flash(), QStringLiteral("Aucune réponse à copier"));
    }

    void finishedWhileHiddenNotifies() {
        QTemporaryDir bin;
        const QString path = bin.filePath(QStringLiteral("claude"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\nprintf '%s\\n' '{\"type\":\"result\",\"result\":\"Voilà\"}'\n");
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (int level : {1, 2, 3})
            setEngine(m_ctx->settings(), level, QStringLiteral("claude"));
        m_agent->catalog().setBinary(QStringLiteral("claude"), path);
        m_agent->startAgent(QStringLiteral("question"), 2);
        // Ctrl W : Hello se masque, l'IA continue.
        emit launcher().requestHide(false);
        QTRY_VERIFY_WITH_TIMEOUT(!m_agent->run()->isThinking(), 5000);
        QCOMPARE(m_notifier->sent, QStringList{"Claude Code a répondu | question — Voilà"});
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
    }

    void agentViewAndPanelLoadWithoutWarnings() {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        registerCore(*m_ctx);
        registerDesktop(*m_ctx);
        registerSearch(*m_ctx);
        registerAppsGrid(*m_ctx);
        registerStyle(*m_ctx);
        registerText(*m_ctx);
        registerSystem(*m_ctx);

        QList<QQmlError> warnings;
        QObject::connect(&m_ctx->engine(), &QQmlEngine::warnings, this,
                         [&warnings](const QList<QQmlError>& errs) { warnings.append(errs); });

        m_ctx->engine().loadFromModule("Hello", "Main");
        QVERIFY(!m_ctx->engine().rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(m_ctx->engine().rootObjects().first());
        QVERIFY(window != nullptr);

        // Pièce jointe affichée dans Panel.qml (Attachment.qml) et placeholder racine adapté.
        const QString file = m_dir.filePath(QStringLiteral("doc.txt"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        const QString file2 = m_dir.filePath(QStringLiteral("doc2.txt"));
        QFile f2(file2);
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.close();
        QVERIFY(m_agent->dropUrls({QUrl::fromLocalFile(file)}));
        QCoreApplication::processEvents();
        QCOMPARE(m_agent->attachments().size(), std::size_t{1});
        auto* placeholder = window->findChild<QObject*>(QStringLiteral("searchPlaceholder"));
        QVERIFY(placeholder != nullptr);
        QCOMPARE(placeholder->property("text").toString(),
                 QStringLiteral("Que doit faire Hermes avec ce fichier ?"));
        QVERIFY(m_agent->dropUrls({QUrl::fromLocalFile(file2)}));
        QCoreApplication::processEvents();
        QCOMPARE(placeholder->property("text").toString(),
                 QStringLiteral("Que doit faire Hermes avec ces fichiers ?"));

        // Ouvre une conversation multi-tours avec Markdown, LaTeX, étapes et un tour délégué -> charge
        // AgentView.qml.
        auto conversation = std::make_shared<Conversation>();
        conversation->turns.emplace_back(
            newTurn(1, QStringLiteral("Formule"), QStringLiteral("Résultat : $\\frac{1}{2}$"),
                    QStringLiteral("answer"), {}, {}, std::nullopt, QStringLiteral("hermes")));
        conversation->turns.emplace_back(newTurn(3, QStringLiteral("Écris un script"),
                                                 QStringLiteral("Script lancé"), QStringLiteral("code"), {},
                                                 {}, std::nullopt, QStringLiteral("claude")));
        conversation->turns.emplace_back(newTurn(
            2, QStringLiteral("Explique"),
            QStringLiteral("## Réponse\n\n$$\n\\sum_{i=1}^n i = \\frac{n(n+1)}{2}\n$$"),
            QStringLiteral("answer"), QStringList{QStringLiteral("$ ls"), QStringLiteral("Lit doc.txt")},
            QStringList{file}, QStringLiteral("sess-1"), QStringLiteral("claude")));
        m_agent->openConversation(conversation);
        QCoreApplication::processEvents();
        QTest::qWait(50);
        QCoreApplication::processEvents();

        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        auto* panel = window->findChild<QQuickItem*>(QStringLiteral("panel"));
        QVERIFY(panel != nullptr);
        QVERIFY(panel->implicitHeight() > 200.0);
        QVERIFY2(warnings.isEmpty(),
                 qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));

        // Mode « / » dans le champ de question de suite : bascule sur ResultList sans avertissement.
        launcher().setQuery(QStringLiteral("/re"));
        QCoreApplication::processEvents();
        QVERIFY(launcher().items()->rowCount() > 0);
        QVERIFY2(warnings.isEmpty(),
                 qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));

        // Retour à la vue conversation puis double Échap vers la racine.
        launcher().setQuery(QString());
        QCoreApplication::processEvents();
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QVERIFY(launcher().handleKey(Qt::Key_Escape, 0, false));
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
        QCoreApplication::processEvents();

        window->close();
        QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(),
                 qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
    }

    // Important 2 : quitter pendant l'exécution détache m_run (aucune notification) et stoppe m_hideTimer.
    void leaveDetachesRunAndStopsTimers() {
        QTemporaryDir bin;
        const QString path = bin.filePath(QStringLiteral("claude"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\ntrap 'sleep 0.1; exit 0' TERM\n"
                "printf '%s\\n' "
                "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{\"type\":"
                "\"text_delta\",\"text\":\"En cours\"}}}'\n"
                "sleep 30 &\nwait $!\n");
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (int level : {1, 2, 3})
            setEngine(m_ctx->settings(), level, QStringLiteral("claude"));
        m_agent->catalog().setBinary(QStringLiteral("claude"), path);

        m_agent->startAgent(QStringLiteral("long"), 2);
        QTRY_VERIFY_WITH_TIMEOUT(m_agent->run() && m_agent->run()->phase() == AgentRun::Phase::Streaming,
                                 5000);
        m_agent->leave();
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
        QVERIFY(m_agent->run() == nullptr);
        // Même si Hello est masqué avant la fin du sous-processus, aucune notification ne part.
        emit launcher().requestHide(false);
        QTest::qWait(400);
        QVERIFY(m_notifier->sent.isEmpty());

        // Quitter un run délégué (niveau 3) annule le minuteur de masquage de 800 ms.
        QSignalSpy hideSpy(&launcher(), &LauncherModel::requestHide);
        m_agent->startAgent(QStringLiteral("un script"), 3);
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QCOMPARE(m_agent->run()->phase(), AgentRun::Phase::Delegated);
        m_agent->leave();
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
        QTest::qWait(1000);
        QCOMPARE(hideSpy.count(), 0);
    }

    // Important 3 : conversation avec turns vide dans chats.json ne provoque pas de UB.
    void emptyTurnsConversationIsGuarded() {
        const QString chatsPath = m_dir.filePath(QStringLiteral("data/hello/chats.json"));
        QDir().mkpath(QFileInfo(chatsPath).path());
        QFile f(chatsPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"id\":\"empty-1\",\"turns\":[]}]");
        f.close();

        // Recharge un service neuf sur ce fichier.
        m_ctx.reset();
        m_ctx = std::make_unique<ApplicationContext>(
            m_dir.filePath(QStringLiteral("settings-%1.json").arg(++m_case)));
        auto desktop = std::make_unique<FakeDesktop>();
        auto notifier = std::make_unique<FakeNotifier>();
        m_desktop = desktop.get();
        m_notifier = notifier.get();
        m_agent = &registerAgentWith(*m_ctx, AgentSetup{std::move(desktop), std::move(notifier), false});
        m_agent->catalog().setBinary(QStringLiteral("claude"), QStringLiteral("/bin/true"));

        m_agent->continueLastInTerminal();
        QCOMPARE(launcher().flash(), QStringLiteral("Aucune conversation à continuer"));
        QVERIFY(m_desktop->terminal.isEmpty());

        m_agent->copyLastAnswer();
        QCOMPARE(launcher().flash(), QStringLiteral("Aucune réponse à copier"));
        QVERIFY(m_desktop->copied.isEmpty());
    }

    // Important 5 : la commande cmd.chats apparaît dans la recherche racine et ouvre le mode « chats ».
    void chatsCommandAppearsInRootSearch() {
        registerDesktop(*m_ctx);
        registerSearch(*m_ctx);
        launcher().setQuery(QStringLiteral("conversations"));
        const QStringList found = ids(launcher());
        QVERIFY2(found.contains(QStringLiteral("cmd.chats")), qPrintable(found.join(QStringLiteral(", "))));
        const int idx = static_cast<int>(found.indexOf(QStringLiteral("cmd.chats")));
        launcher().select(idx);
        launcher().activate(QStringLiteral("primary"));
        QCOMPARE(launcher().mode(), QStringLiteral("chats"));
    }

    // Mineur 4 & 7 : bornage assistantName(form) et attachmentsFromClipboard().
    void assistantNameClampsAndClipboardAttachmentsWork() {
        QCOMPARE(m_agent->assistantName(-5), m_agent->assistantName(0));
        QCOMPARE(m_agent->assistantName(99), m_agent->assistantName(2));

        const QString file = m_dir.filePath(QStringLiteral("clip.txt"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QMimeData urlMime;
        urlMime.setUrls({QUrl::fromLocalFile(file), QUrl::fromLocalFile(QStringLiteral("/nexistepas-xyz"))});
        const auto fromUrls = attachmentsFromClipboard(&urlMime);
        QVERIFY(fromUrls.has_value());
        QCOMPARE(fromUrls->size(), std::size_t{1});
        QCOMPARE(fromUrls->front().path, file);

        QMimeData imageMime;
        QImage img(4, 4, QImage::Format_ARGB32);
        img.fill(Qt::red);
        imageMime.setImageData(img);
        const auto fromImg = attachmentsFromClipboard(&imageMime);
        QVERIFY(fromImg.has_value());
        QCOMPARE(fromImg->size(), std::size_t{1});
        QVERIFY(QFileInfo::exists(fromImg->front().path));
        QVERIFY(fromImg->front().isImage());
        QFile::remove(fromImg->front().path);

        // Image + texte : laissé au collage texte standard.
        imageMime.setText(QStringLiteral("texte"));
        QVERIFY(!attachmentsFromClipboard(&imageMime).has_value());
    }

    // Important 4 : détruire AgentService avant la réponse du portail ne provoque pas de UAF.
    void stepAsideAfterDestroyIsSafe() {
        m_agent->pickFiles();
        QVERIFY(static_cast<bool>(m_desktop->pendingPick));
        auto callback = std::move(m_desktop->pendingPick);
        m_ctx.reset();
        m_agent = nullptr;
        m_desktop = nullptr;
        m_notifier = nullptr;
        callback({Attachment{QStringLiteral("/tmp/inexistant.txt")}});
    }

    // Intégration : WindowController (visibilité, reprise arrière-plan, clic notification) et
    // Updater::busy().
    void windowControllerBackgroundResumeAndUpdaterBusy() {
        m_ctx.reset();
        m_ctx = std::make_unique<ApplicationContext>(
            m_dir.filePath(QStringLiteral("settings-%1.json").arg(++m_case)));
        registerDesktop(*m_ctx);
        registerSearch(*m_ctx);
        registerSystem(*m_ctx);
        auto desktop = std::make_unique<FakeDesktop>();
        auto notifier = std::make_unique<FakeNotifier>();
        m_desktop = desktop.get();
        m_notifier = notifier.get();
        m_agent = &registerAgentWith(*m_ctx, AgentSetup{std::move(desktop), std::move(notifier), false});

        auto& window = m_ctx->service<WindowController>();
        auto& updater = m_ctx->service<Updater>();
        // Pas de vraie vérification GitHub à l'ouverture : Updater::busy() suivrait la requête réseau, pas
        // l'IA.
        m_ctx->settings().setValue(QStringLiteral("autoUpdateCheck"), false);
        QQuickWindow qwindow;
        qwindow.resize(720, 400);
        window.attach(&qwindow);
        window.show();
        QVERIFY(window.visible());

        QTemporaryDir bin;
        const QString path = bin.filePath(QStringLiteral("claude"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(
            "#!/bin/sh\nsleep 0.2\nprintf '%s\\n' '{\"type\":\"result\",\"result\":\"Réponse prête\"}'\n");
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (int level : {1, 2, 3})
            setEngine(m_ctx->settings(), level, QStringLiteral("claude"));
        m_agent->catalog().setBinary(QStringLiteral("claude"), path);

        m_agent->startAgent(QStringLiteral("question"), 2);
        QVERIFY(m_agent->thinking());
        QVERIFY(!updater.ready());

        // Masquage via WindowController (Ctrl W / bascule) : l'IA continue et l'installation attend.
        window.hide(false);
        QVERIFY(!window.visible());
        QVERIFY(!updater.ready());
        QVERIFY(!updater.busy());
        QVERIFY(m_agent->inBackground());

        // L'IA termine pendant que Hello est masqué : notification + résultat non vu.
        QTRY_VERIFY_WITH_TIMEOUT(!m_agent->thinking(), 5000);
        QVERIFY(updater.ready());
        QVERIFY(m_agent->unseenResult());
        QVERIFY(m_agent->inBackground());
        QCOMPARE(m_notifier->sent, QStringList{"Claude Code a répondu | question — Réponse prête"});
        QVERIFY(static_cast<bool>(m_notifier->lastActivated));

        // Clic sur la notification : rouvre Hello sur la réponse sans réinitialiser à la racine.
        m_notifier->lastActivated();
        QVERIFY(window.visible());
        QCOMPARE(launcher().mode(), QStringLiteral("agent"));
        QVERIFY(!m_agent->unseenResult());
        QVERIFY(!m_agent->inBackground());

        // Une fois la réponse vue, masquer puis rouvrir ramène proprement à la racine (et détache m_run).
        window.hide(false);
        window.show();
        QCOMPARE(launcher().mode(), QStringLiteral("root"));
        QVERIFY(m_agent->run() == nullptr);
    }
};

QTEST_MAIN(AgentModeTest)
#include "AgentModeTest.moc"
