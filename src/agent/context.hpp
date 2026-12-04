#pragma once

#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

class QMimeData;

namespace hello::agent {

// Fichier, image collée ou capture d'écran joint à une demande (context.py:Attachment).
struct Attachment {
    QString path;
    bool screenshot = false;

    QString name() const;
    bool isImage() const;
    bool isFolder() const;
    bool operator==(const Attachment& other) const { return path == other.path; }
};

// Dossier des captures et des images collées, vidé au lancement de Hello.
QString attachmentsFolder();
void cleanUpAttachments();
// Nouveau fichier dans ce dossier : « <prefix>-<ms>.<ext> ».
QString newAttachmentFile(const QString& prefix, const QString& ext = QStringLiteral("png"));

// Fichiers copiés dans le gestionnaire de fichiers, ou image sans fichier (capture copiée) ; nullopt s'il n'y
// a ni l'un ni l'autre (Ctrl V colle alors le texte, comme d'habitude).
std::optional<std::vector<Attachment>> attachmentsFromClipboard(const QMimeData* data);

// Ce que l'IA sait de la situation au moment de la demande (context.py:Context).
class Context {
public:
    explicit Context(std::vector<Attachment> attachments = {}, QString history = {});

    const std::vector<Attachment>& attachments() const { return m_attachments; }
    const QString& history() const { return m_history; }
    std::optional<Attachment> firstImage() const;
    QString block() const;
    // Pour le routeur, qui n'a aucun outil et ne voit pas les fichiers.
    QString routerNote() const;

private:
    std::vector<Attachment> m_attachments;
    QString m_history;
};

} // namespace hello::agent
