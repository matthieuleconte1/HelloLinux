#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <map>
#include <utility>

class QProcess;

namespace hello {

namespace shell_utils {

// Découpe au premier espace : ("cd", "~/code") pour "cd  ~/code".
std::pair<QString, QString> splitFirst(QStringView s);

// Vrai si la commande contient un opérateur shell (&&, ||, ;, |, >, <, `, $().
bool hasOperators(QStringView s);

// Échappe un argument pour le shell POSIX (équivalent de shlex.quote).
QString shellQuote(const QString& s);
// Arguments échappés et joints par des espaces (équivalent de shlex.join).
QString shellJoin(const QStringList& words);

} // namespace shell_utils

// Cache du PATH du shell de connexion et des commandes exécutables.
class ShellPathCache : public QObject {
    Q_OBJECT

public:
    explicit ShellPathCache(QObject* parent = nullptr);
    ~ShellPathCache() override;

    void loadUserPathAsync(const QString& userShell);
    QString userPath() const;
    bool isCommand(const QString& word) const;
    void setPathDirs(QStringList dirs);

private:
    QStringList m_pathDirs;
    mutable std::map<QString, bool> m_commandCache;
    QPointer<QProcess> m_loadProc;
};

} // namespace hello
