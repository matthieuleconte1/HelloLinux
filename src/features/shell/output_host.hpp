#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class DesktopActions;
class LauncherModel;
class Settings;
class ShellHistory;
class ShellPathCache;
class ShellRun;

// View host de l'écran de sortie terminal (mode « output ») et des exécutions silencieuses.
class OutputHost : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString command READ command NOTIFY changed)
    Q_PROPERTY(QString richText READ richText NOTIFY changed)
    Q_PROPERTY(QString plainText READ plainText NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool finished READ finished NOTIFY changed)
    Q_PROPERTY(bool succeeded READ succeeded NOTIFY changed)
    Q_PROPERTY(int exitStatus READ exitStatus NOTIFY changed)
    Q_PROPERTY(QString elapsed READ elapsed NOTIFY changed)
    Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY changed)
    Q_PROPERTY(int version READ version NOTIFY changed)

public:
    OutputHost(LauncherModel& launcher, Settings& settings, DesktopActions& desktop, ShellHistory& history,
               ShellPathCache& pathCache, QObject* parent = nullptr);
    ~OutputHost() override;

    Q_INVOKABLE void cancel();
    Q_INVOKABLE void rerun();
    Q_INVOKABLE void openInTerminal();
    Q_INVOKABLE void copyOutput();

    void startRun(const QString& command, int columns = 90);
    void runSilently(const QString& command, const QString& name);

    QString command() const;
    QString richText() const;
    QString plainText() const;
    bool running() const;
    bool finished() const;
    bool succeeded() const;
    int exitStatus() const;
    QString elapsed() const;
    bool isEmpty() const;
    int version() const;
    ShellRun* currentRun() const { return m_run; }

signals:
    void changed();

private:
    LauncherModel& m_launcher;
    Settings& m_settings;
    DesktopActions& m_desktop;
    ShellHistory& m_history;
    ShellPathCache& m_pathCache;

    ShellRun* m_run = nullptr;
    std::vector<ShellRun*> m_silentRuns;
    QTimer m_elapsedTimer;
};

class OutputMode : public Mode {
    Q_OBJECT

public:
    explicit OutputMode(OutputHost& host, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("output"); }
    QString title() const override { return QStringLiteral("Terminal"); }
    QString icon() const override { return QStringLiteral("hello-terminal-symbolic"); }
    QString placeholder() const override { return {}; }
    std::vector<Item> items(const QString&) override { return {}; }
    QUrl view() const override;

    bool handleActivate(const QString& kind) override;
    bool handleBack() override;
    bool handleKey(int key, int modifiers) override;
    void onLeave() override;

private:
    OutputHost& m_host;
};

} // namespace hello
