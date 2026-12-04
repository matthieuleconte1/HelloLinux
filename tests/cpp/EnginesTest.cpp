#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "agent/agent_run.hpp"
#include "agent/confirm.hpp"
#include "agent/engines.hpp"
#include "core/settings.hpp"

using namespace hello;
using namespace hello::agent;

namespace {

void write(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

} // namespace

// Cas de tests/test_agent.py (LevelConfigTests, RouteTests, EscapeConfirmationTests), valeurs identiques.
class EnginesTest : public QObject {
    Q_OBJECT

private slots:
    void argumentsPerEngine() {
        EngineCatalog catalog;
        const LevelConfig c(QStringLiteral("claude"), {}, QStringLiteral("sonnet"), QStringLiteral("high"));
        QCOMPARE(c.modelArgs(), (QStringList{"--model", "sonnet", "--effort", "high"}));
        QCOMPARE(c.routerArgs(QStringLiteral("p")).mid(0, 2), (QStringList{"-p", "p"}));
        QVERIFY(c.routerArgs(QStringLiteral("p")).contains(QStringLiteral("--no-session-persistence")));
        QCOMPARE(c.terminalCommand(QStringLiteral("fais ça")),
                 QStringLiteral("claude 'fais ça' --model sonnet --effort high"));
        const LevelConfig x(QStringLiteral("codex"), {}, QStringLiteral("gpt-6-luna"), QStringLiteral("low"));
        QCOMPARE(x.modelArgs(), (QStringList{"-m", "gpt-6-luna", "-c", "model_reasoning_effort=\"low\""}));
        QVERIFY(x.streamsRouter() && x.needsTimeout());
        QCOMPARE(x.resumeCommand(QStringLiteral("abc")), QStringLiteral("codex resume abc"));
        const LevelConfig h(QStringLiteral("hermes"), QStringLiteral("anthropic"),
                            QStringLiteral("claude-sonnet-5-5"), QStringLiteral("medium"));
        QCOMPARE(h.modelArgs(), (QStringList{"-m", "claude-sonnet-5-5", "--provider", "anthropic",
                                             "--reasoning", "medium"}));
        QVERIFY(!h.needsTimeout());
        QCOMPARE(LevelConfig(QStringLiteral("inconnu"), {}, {}, {}).engine, QStringLiteral("hermes"));
    }

    void workArguments() {
        const Context context(
            {Attachment{QStringLiteral("/tmp/a.png")}, Attachment{QStringLiteral("/tmp/b.txt")}});
        const LevelConfig h(QStringLiteral("hermes"), {}, {}, {});
        const QStringList hermes = h.workArgs(QStringLiteral("p"), context, QStringLiteral("/w"));
        QCOMPARE(hermes.mid(0, 11), (QStringList{"chat", "-q", "p", "--format", "stream-json", "--max-turns",
                                                 "30", "--run-budget", "300", "-t", HERMES_WORK_TOOLS}));
        QCOMPARE(hermes.mid(11), (QStringList{"--image", "/tmp/a.png"}));
        const LevelConfig x(QStringLiteral("codex"), {}, {}, {});
        QCOMPARE(x.workArgs(QStringLiteral("p"), context, QStringLiteral("/w")),
                 (QStringList{"--search", "exec", "p", "--json", "--skip-git-repo-check", "-s",
                              "workspace-write", "-c", "sandbox_workspace_write.network_access=true", "-C",
                              "/w", "-i", "/tmp/a.png"}));
        const LevelConfig c(QStringLiteral("claude"), {}, QStringLiteral("opus"), {});
        const QStringList claude = c.workArgs(QStringLiteral("p"), context, QStringLiteral("/w"));
        QCOMPARE(claude.mid(0, 6), (QStringList{"-p", "p", "--output-format", "stream-json", "--verbose",
                                                "--include-partial-messages"}));
        QVERIFY(claude.contains(QStringLiteral("dontAsk")));
        QCOMPARE(claude.mid(claude.size() - 2), (QStringList{"--model", "opus"}));
    }

    void terminalAndResume() {
        QCOMPARE(LevelConfig(QStringLiteral("hermes"), QStringLiteral("nous"), QStringLiteral("m"), {})
                     .resumeCommand(QStringLiteral("s 1")),
                 QStringLiteral("hermes chat --resume 's 1' -m m --provider nous"));
        QCOMPARE(LevelConfig(QStringLiteral("claude"), {}, {}, {}).resumeCommand(QStringLiteral("x")),
                 QStringLiteral("claude --resume x"));
        QCOMPARE(LevelConfig(QStringLiteral("hermes"), {}, {}, {}).terminalCommand(QStringLiteral("l'app")),
                 QStringLiteral("hermes chat -q 'l'\"'\"'app'"));
        QCOMPARE(shellQuote(QString()), QStringLiteral("''"));
    }

    void setEngineTakesItsDefaults() {
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        EngineCatalog catalog;
        setEngine(settings, 2, QStringLiteral("claude"));
        QCOMPARE(settings.value(QStringLiteral("agentResearchEngine")).toString(), QStringLiteral("claude"));
        QCOMPARE(settings.value(QStringLiteral("agentResearchModel")).toString(), QStringLiteral("sonnet"));
        QCOMPARE(settings.value(QStringLiteral("agentResearchReasoning")).toString(),
                 QStringLiteral("medium"));
        QCOMPARE(LevelConfig::of(2, settings).label(catalog), QStringLiteral("Sonnet 5.5 · Claude Code"));
        QCOMPARE(assistant(settings)[0], QStringLiteral("l'IA"));
        for (int level : {1, 3})
            setEngine(settings, level, QStringLiteral("claude"));
        QCOMPARE(assistant(settings)[0], QStringLiteral("Claude Code"));
    }

    void labels() {
        EngineCatalog catalog;
        QCOMPARE(LevelConfig(QStringLiteral("hermes"), {}, {}, {}).label(catalog),
                 QStringLiteral("modèle par défaut de Hermes"));
        QCOMPARE(LevelConfig(QStringLiteral("hermes"), QStringLiteral("openai-codex"),
                             QStringLiteral("gpt-6-luna"), {})
                     .label(catalog),
                 QStringLiteral("gpt-6-luna (OpenAI (ChatGPT))"));
        QCOMPARE(LevelConfig(QStringLiteral("codex"), {}, {}, {}).label(catalog),
                 QStringLiteral("modèle par défaut · Codex"));
    }

    void codexModelsCache() {
        QTemporaryDir home;
        write(home.filePath(QStringLiteral(".codex/models_cache.json")),
              "{\"models\": [{\"slug\": \"gpt-6-luna\", \"display_name\": \"Luna\"}, {\"slug\": \"hidden\", "
              "\"visibility\": \"hide\"},\n"
              "                 {\"slug\": \"gpt-6.1-sol\"}]}");
        const auto models = EngineCatalog::codexModelList(home.path());
        QCOMPARE(models.size(), std::size_t{2});
        QCOMPARE(models[0].id, QStringLiteral("gpt-6-luna"));
        QCOMPARE(models[0].name, QStringLiteral("Luna"));
        QCOMPARE(models[1].id, QStringLiteral("gpt-6.1-sol"));
        QCOMPARE(models[1].name, QStringLiteral("gpt-6.1-sol"));
    }

    void hermesAccounts() {
        QTemporaryDir home;
        write(
            home.filePath(QStringLiteral(".hermes/auth.json")),
            R"({"providers": {"anthropic": {}}, "credential_pool": {"openai-codex": {}, "anthropic": {}}})");
        write(home.filePath(QStringLiteral(".hermes/config.yaml")),
              "display:\n  provider: faux\nmodel:\n  default: x\n  provider: \"openrouter\"\n");
        write(
            home.filePath(QStringLiteral(".hermes/provider_models_cache.json")),
            R"({"anthropic": {"models": ["claude-sonnet-5-5"]}, "openai-codex": {"models": ["gpt-6-luna"]}})");
        const auto accounts = EngineCatalog::loadHermesAccounts(home.filePath(QStringLiteral(".hermes")));
        QCOMPARE(accounts.providers, (QStringList{"openai-codex", "anthropic", "openrouter"}));
        QCOMPARE(accounts.models.size(), std::size_t{2});
        QCOMPARE(accounts.models[0].first, QStringLiteral("openai-codex"));
        QCOMPARE(accounts.models[0].second, QStringLiteral("gpt-6-luna"));
    }

    void adaptModelsFallsBackToConnectedAccount() {
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        EngineCatalog catalog;
        catalog.setHermesAccounts({{QStringLiteral("anthropic")},
                                   {{QStringLiteral("anthropic"), QStringLiteral("claude-haiku-4.5")},
                                    {QStringLiteral("anthropic"), QStringLiteral("claude-sonnet-5-5")}}});
        settings.setValue(QStringLiteral("agentDefaultProvider"), QStringLiteral("nous"));
        settings.setValue(QStringLiteral("agentDefaultModel"), QStringLiteral("m"));
        catalog.adaptModels(settings);
        QCOMPARE(settings.value(QStringLiteral("agentRouterProvider")).toString(),
                 QStringLiteral("anthropic"));
        QCOMPARE(settings.value(QStringLiteral("agentRouterModel")).toString(),
                 QStringLiteral("claude-haiku-4.5"));
        QCOMPARE(settings.value(QStringLiteral("agentResearchModel")).toString(),
                 QStringLiteral("claude-sonnet-5-5"));
        QCOMPARE(settings.value(QStringLiteral("agentDefaultProvider")).toString(), QString());
        QCOMPARE(settings.value(QStringLiteral("agentDefaultModel")).toString(), QString());
    }

    void routeStripsCopiedLevelHint() {
        const auto route = [](const char* text) {
            const Route r = parseRoute(QString::fromUtf8(text));
            return std::pair{r.target, r.content};
        };
        QCOMPARE(route("ANSWER: 51 — level 1, fast"), std::pair(Route::Answer, QStringLiteral("51")));
        QCOMPARE(route("ANSWER: 51 - level 1"), std::pair(Route::Answer, QStringLiteral("51")));
        QCOMPARE(route("Bien sûr. WORK: ouvre Dolphin — level 2, research and action"),
                 std::pair(Route::Work, QStringLiteral("ouvre Dolphin")));
        QCOMPARE(route("CODE: script de sauvegarde"),
                 std::pair(Route::Code, QStringLiteral("script de sauvegarde")));
        QCOMPARE(
            route("ANSWER: le niveau 1 — level 1 est le plus bas, puis level 2"),
            std::pair(Route::Answer, QStringLiteral("le niveau 1 — level 1 est le plus bas, puis level 2")));
        QCOMPARE(route("Juste du texte"), std::pair(Route::Answer, QStringLiteral("Juste du texte")));
    }

    void escapeSecondPressInWindowConfirms() {
        EscapeConfirmation c;
        QVERIFY(!c.press(QStringLiteral("cancel"), 10));
        QVERIFY(c.press(QStringLiteral("cancel"), 11));
        // Confirmé : on repart de zéro.
        QVERIFY(!c.press(QStringLiteral("cancel"), 11.5));
    }

    void escapeWindowExpires() {
        EscapeConfirmation c;
        QVERIFY(!c.press(QStringLiteral("leave"), 0));
        QVERIFY(!c.press(QStringLiteral("leave"), 2.6));
        QVERIFY(c.press(QStringLiteral("leave"), 3));
    }

    void escapeOtherActionOrResetStartsOver() {
        EscapeConfirmation c;
        c.press(QStringLiteral("cancel"), 0);
        QVERIFY(!c.press(QStringLiteral("leave"), 0.5));
        c.reset();
        QVERIFY(!c.press(QStringLiteral("leave"), 1));
    }
};

QTEST_GUILESS_MAIN(EnginesTest)
#include "EnginesTest.moc"
