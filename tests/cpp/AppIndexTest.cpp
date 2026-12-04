#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

#include "search/app_index.hpp"

using namespace hello;

namespace {

class ScopedEnv {
public:
    ScopedEnv(const char* name, const QByteArray& value) : m_name(name) {
        if (qEnvironmentVariableIsSet(name)) {
            m_hadOld = true;
            m_old = qgetenv(name);
        }
        if (value.isNull())
            qunsetenv(name);
        else
            qputenv(name, value);
    }
    ~ScopedEnv() {
        if (m_hadOld)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }

private:
    const char* m_name;
    bool m_hadOld = false;
    QByteArray m_old;
};

void writeFile(const QString& path, const QByteArray& content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(content), content.size());
}

const App* findApp(const AppIndex& index, const QString& desktopId) {
    for (const App& a : index.apps())
        if (a.desktopId == desktopId) return &a;
    return nullptr;
}

QStringList desktopIds(const AppIndex& index) {
    QStringList out;
    for (const App& a : index.apps())
        out << a.desktopId;
    return out;
}

} // namespace

class AppIndexTest : public QObject {
    Q_OBJECT

private slots:
    void filtersAndLocalizesFixtures() {
        QTemporaryDir emptyHome;
        const QString dataDir = QStringLiteral(QT_TESTCASE_SOURCEDIR "/data");
        ScopedEnv xdgHome("XDG_DATA_HOME", emptyHome.path().toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv lcMsg("LC_MESSAGES", {});
        ScopedEnv language("LANGUAGE", {});

        AppIndex index;
        // Ignorés : nodisplay, hidden, gnome-only (sous KDE), missing-tryexec, Hello lui-même.
        QVERIFY(findApp(index, QStringLiteral("nodisplay.desktop")) == nullptr);
        QVERIFY(findApp(index, QStringLiteral("hidden.desktop")) == nullptr);
        QVERIFY(findApp(index, QStringLiteral("gnome-only.desktop")) == nullptr);
        QVERIFY(findApp(index, QStringLiteral("missing-tryexec.desktop")) == nullptr);
        // Comme Gio : un Exec dont le programme est introuvable n'est pas listé.
        QVERIFY(findApp(index, QStringLiteral("missing-exec.desktop")) == nullptr);
        QVERIFY(findApp(index, QStringLiteral("io.github.matthieuleconte1.Hello.desktop")) == nullptr);

        // Présents : editor (Name[fr]), files, firefox, code.
        const App* editor = findApp(index, QStringLiteral("editor.desktop"));
        QVERIFY(editor != nullptr);
        QCOMPARE(editor->name, QStringLiteral("Éditeur de texte"));
        QCOMPARE(editor->id, QStringLiteral("app:editor.desktop"));

        const App* firefox = findApp(index, QStringLiteral("firefox.desktop"));
        QVERIFY(firefox != nullptr);
        QCOMPARE(firefox->name, QStringLiteral("Firefox"));
        QCOMPARE(firefox->icon, QStringLiteral("firefox"));
        QCOMPARE(firefox->flatpak, false);
        QVERIFY(firefox->keywords.contains(QStringLiteral("navigateur")));

        // Nom affiché comme g_app_info_get_display_name : X-GNOME-FullName d'abord ; valeurs rognées.
        const App* gimp = findApp(index, QStringLiteral("fullname.desktop"));
        QVERIFY(gimp != nullptr);
        QCOMPARE(gimp->name, QStringLiteral("GNU Image Manipulation Program"));
    }

    void onlyShowInMatchesGnome() {
        QTemporaryDir emptyHome;
        const QString dataDir = QStringLiteral(QT_TESTCASE_SOURCEDIR "/data");
        ScopedEnv xdgHome("XDG_DATA_HOME", emptyHome.path().toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "ubuntu:GNOME");
        ScopedEnv lang("LANG", "C");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        AppIndex index;
        QVERIFY(findApp(index, QStringLiteral("gnome-only.desktop")) != nullptr);
        const App* editor = findApp(index, QStringLiteral("editor.desktop"));
        QVERIFY(editor != nullptr);
        QCOMPARE(editor->name, QStringLiteral("Text Editor"));
    }

    void priorityAndFlatpakAndDuplicateNames() {
        QTemporaryDir tmp;
        const QString highDir = tmp.filePath(QStringLiteral("high"));
        const QString lowDir = tmp.filePath(QStringLiteral("low"));
        const QString flatpakDir = tmp.filePath(QStringLiteral("flatpak/exports/share"));

        writeFile(highDir + QStringLiteral("/applications/firefox.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Firefox\nExec=/bin/true --high\n");
        writeFile(lowDir + QStringLiteral("/applications/firefox.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Firefox Old\nExec=/bin/true --low\n");
        writeFile(flatpakDir + QStringLiteral("/applications/org.mozilla.firefox.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Firefox\nExec=/bin/true --flatpak\n");
        // Hidden dans high masque low pour le même desktopId.
        writeFile(highDir + QStringLiteral("/applications/shadowed.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Shadow\nExec=/bin/true\nHidden=true\n");
        writeFile(lowDir + QStringLiteral("/applications/shadowed.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Shadow\nExec=/bin/true\n");

        ScopedEnv xdgHome("XDG_DATA_HOME", tmp.filePath(QStringLiteral("empty")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", (highDir + u':' + lowDir + u':' + flatpakDir).toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        AppIndex index;
        QVERIFY(findApp(index, QStringLiteral("shadowed.desktop")) == nullptr);

        const App* sysFx = findApp(index, QStringLiteral("firefox.desktop"));
        QVERIFY(sysFx != nullptr);
        QCOMPARE(sysFx->exec, QStringLiteral("/bin/true --high"));
        QCOMPARE(sysFx->flatpak, false);
        QCOMPARE(sysFx->detail, QStringLiteral("Système · firefox.desktop"));

        const App* fpFx = findApp(index, QStringLiteral("org.mozilla.firefox.desktop"));
        QVERIFY(fpFx != nullptr);
        QCOMPARE(fpFx->flatpak, true);
        QCOMPARE(fpFx->detail, QStringLiteral("Flatpak · org.mozilla.firefox.desktop"));
    }

    void matchesPythonListing() {
        QTemporaryDir emptyHome;
        const QString dataDir = QStringLiteral(QT_TESTCASE_SOURCEDIR "/data");
        ScopedEnv xdgHome("XDG_DATA_HOME", emptyHome.path().toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv lcMsg("LC_MESSAGES", {});
        ScopedEnv language("LANGUAGE", {});

        AppIndex index;
        const QStringList cppIds = desktopIds(index);

        QProcess py;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_DATA_HOME"), emptyHome.path());
        env.insert(QStringLiteral("XDG_DATA_DIRS"), dataDir);
        env.insert(QStringLiteral("XDG_CURRENT_DESKTOP"), QStringLiteral("KDE"));
        env.insert(QStringLiteral("LANG"), QStringLiteral("fr_FR.UTF-8"));
        env.remove(QStringLiteral("LC_ALL"));
        env.remove(QStringLiteral("LC_MESSAGES"));
        env.remove(QStringLiteral("LANGUAGE"));
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), emptyHome.filePath(QStringLiteral("cfg")));
        py.setProcessEnvironment(env);
        py.setWorkingDirectory(QStringLiteral(QT_TESTCASE_SOURCEDIR "/../.."));
        py.start(QStringLiteral("python3"),
                 {QStringLiteral("-c"),
                  QStringLiteral("from hello.apps import AppIndex; "
                                 "print('\\n'.join(a.desktop_id for a in AppIndex._scan()))")});
        QVERIFY(py.waitForFinished(10000));
        QVERIFY2(py.exitCode() == 0, py.readAllStandardError().constData());

        const QString stdoutText = QString::fromUtf8(py.readAllStandardOutput()).trimmed();
        const QStringList pyIds = stdoutText.isEmpty() ? QStringList{} : stdoutText.split(u'\n');
        QCOMPARE(cppIds, pyIds);
    }

    void appScoreAndLaunchAndWatcher() {
        QTemporaryDir tmp;
        const QString appsDir = tmp.filePath(QStringLiteral("data/applications"));
        writeFile(appsDir + QStringLiteral("/alpha.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Alpha\nGenericName=Calculator\n"
                  "Keywords=math;numbers;\nExec=/bin/true %u\n");

        ScopedEnv xdgHome("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", tmp.filePath(QStringLiteral("empty")).toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "C");

        AppIndex index;
        const App* alpha = findApp(index, QStringLiteral("alpha.desktop"));
        QVERIFY(alpha != nullptr);
        QCOMPARE(alpha->score(QStringLiteral("alpha")), std::optional<int>{1000});
        // GenericName "calculator" → 1000 - 5 = 995
        QCOMPARE(alpha->score(QStringLiteral("calculator")), std::optional<int>{995});
        // Keyword "math" (len >= 3) → 500
        QCOMPARE(alpha->score(QStringLiteral("math")), std::optional<int>{500});
        // Lancement effectif de /bin/true
        QVERIFY(index.launch(*alpha));

        // Surveillance du dossier (regroupement 1 s).
        QSignalSpy spy(&index, &AppIndex::appsChanged);
        writeFile(appsDir + QStringLiteral("/beta.desktop"),
                  "[Desktop Entry]\nType=Application\nName=Beta\nExec=/bin/true\n");
        QTRY_VERIFY_WITH_TIMEOUT(spy.count() >= 1, 3000);
        QVERIFY(findApp(index, QStringLiteral("beta.desktop")) != nullptr);
    }
};

QTEST_GUILESS_MAIN(AppIndexTest)
#include "AppIndexTest.moc"
