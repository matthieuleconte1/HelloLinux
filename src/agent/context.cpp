#include "agent/context.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMimeData>
#include <QMimeDatabase>
#include <QSysInfo>
#include <QUrl>
#include <unistd.h>

namespace hello::agent {

namespace {

QString distribution() {
    QFile f(QStringLiteral("/etc/os-release"));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("Linux");
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QLatin1String("PRETTY_NAME="))) {
            QString value = line.mid(line.indexOf(u'=') + 1).trimmed();
            while (value.startsWith(u'"'))
                value.remove(0, 1);
            while (value.endsWith(u'"'))
                value.chop(1);
            return value;
        }
    }
    return QStringLiteral("Linux");
}

QString envOr(const char* name, const QString& fallback) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value;
}

} // namespace

QString Attachment::name() const {
    if (screenshot) return QStringLiteral("Capture d'écran");
    const QString base = QFileInfo(path).fileName();
    return base.isEmpty() ? path : base;
}

bool Attachment::isImage() const {
    static const QMimeDatabase DB;
    return DB.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("image/"));
}

bool Attachment::isFolder() const {
    return QFileInfo(path).isDir();
}

QString attachmentsFolder() {
    return QDir::tempPath() + QStringLiteral("/hello-attachments-%1").arg(getuid());
}

void cleanUpAttachments() {
    QDir(attachmentsFolder()).removeRecursively();
}

QString newAttachmentFile(const QString& prefix, const QString& ext) {
    const QString folder = attachmentsFolder();
    QDir().mkpath(folder);
    QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return folder + QStringLiteral("/%1-%2.%3").arg(prefix).arg(QDateTime::currentMSecsSinceEpoch()).arg(ext);
}

std::optional<std::vector<Attachment>> attachmentsFromClipboard(const QMimeData* data) {
    if (!data) return std::nullopt;
    if (data->hasUrls()) {
        std::vector<Attachment> files;
        for (const QUrl& url : data->urls())
            if (url.isLocalFile() && QFileInfo::exists(url.toLocalFile()))
                files.push_back({url.toLocalFile()});
        if (!files.empty()) return files;
    }
    // Une image sans texte (capture copiée, image d'une page web) : enregistrée comme fichier.
    if (data->hasImage() && !data->hasText()) {
        const QImage image = qvariant_cast<QImage>(data->imageData());
        if (image.isNull()) return std::nullopt;
        const QString path = newAttachmentFile(QStringLiteral("Image"));
        if (!image.save(path, "PNG")) return std::nullopt;
        return std::vector<Attachment>{{path}};
    }
    return std::nullopt;
}

Context::Context(std::vector<Attachment> attachments, QString history)
    : m_attachments(std::move(attachments)), m_history(std::move(history)) {}

std::optional<Attachment> Context::firstImage() const {
    for (const Attachment& a : m_attachments)
        if (a.isImage()) return a;
    return std::nullopt;
}

QString Context::block() const {
    const QString desktop = envOr("XDG_CURRENT_DESKTOP", QStringLiteral("?"));
    const QString session = envOr("XDG_SESSION_TYPE", QStringLiteral("?"));
    QStringList lines{
        QStringLiteral("- %1 (kernel %2), desktop %3 on %4, user home: %5")
            .arg(distribution(), QSysInfo::kernelVersion(), desktop, session, QDir::homePath())};
    if (!m_attachments.empty()) {
        lines.append(
            QStringLiteral("- Files attached by the user (local paths; look at images with vision_analyze, "
                           "read others with read_file):"));
        for (const Attachment& a : m_attachments) {
            const QString kind = a.screenshot   ? QStringLiteral("screenshot of the user's screen")
                                 : a.isImage()  ? QStringLiteral("image")
                                 : a.isFolder() ? QStringLiteral("folder")
                                                : QStringLiteral("file");
            lines.append(QStringLiteral("  - %1 (%2)").arg(a.path, kind));
        }
    }
    QString block = QStringLiteral("Context from Hello:\n") + lines.join(u'\n');
    if (!m_history.isEmpty())
        block += QStringLiteral("\n\nThis is a follow-up. Earlier in this conversation (oldest first):\n") +
                 m_history;
    return block;
}

QString Context::routerNote() const {
    if (m_attachments.empty()) return block();
    return block() + QStringLiteral("\nYou cannot see the attachments: if the request depends on their "
                                    "content, never use ANSWER.");
}

} // namespace hello::agent
