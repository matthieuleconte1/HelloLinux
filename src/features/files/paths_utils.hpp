#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>
#include <optional>

namespace hello::files {

// Développe ./code, code, ~/code en chemin absolu normalisé (répertoire de base = home).
QString expandPath(QStringView raw, const QString& home = {});

// Remplace le préfixe home par ~.
QString abbreviatePath(QStringView path, const QString& home = {});

// Vrai si `path` est un dossier existant.
bool isFolder(const QString& path);

// Complétion façon Tab : entrées du dossier parent correspondant au préfixe.
QStringList completions(QStringView raw, bool foldersOnly, int limit = 8, const QString& home = {});

// Branche git courante en lisant .git/HEAD sans lancer de sous-processus.
std::optional<QString> gitBranch(const QString& path);

// Chemin décodé d'un lien file:// (ou nullopt).
std::optional<QString> fileUrlPath(QStringView text);

} // namespace hello::files
