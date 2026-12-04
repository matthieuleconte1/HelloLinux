#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class ApplicationContext;
class ClipboardStore;
class DataControl;
class LauncherModel;

// Mode et view host du presse-papiers (liste groupée par jour à gauche, aperçu à droite, filtre par type).
class ClipboardMode : public Mode {
    Q_OBJECT
    Q_PROPERTY(QString typeFilter READ typeFilter WRITE setTypeFilter NOTIFY typeFilterChanged)
    Q_PROPERTY(QString typeFilterLabel READ typeFilterLabel NOTIFY typeFilterChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedKind READ selectedKind NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedTitle READ selectedTitle NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedDetail READ selectedDetail NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedDateText READ selectedDateText NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedSource READ selectedSource NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionInfoChanged)
    Q_PROPERTY(bool selectedLooksLikeCode READ selectedLooksLikeCode NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedImageUrl READ selectedImageUrl NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedHexColor READ selectedHexColor NOTIFY selectionInfoChanged)
    Q_PROPERTY(QStringList selectedFiles READ selectedFiles NOTIFY selectionInfoChanged)
    Q_PROPERTY(bool selectedPinned READ selectedPinned NOTIFY selectionInfoChanged)

public:
    static constexpr std::size_t MAX_DISPLAYED = 200;

    ClipboardMode(ClipboardStore& store, DataControl& dataControl, LauncherModel& launcher,
                  QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("clipboard"); }
    QString title() const override { return QStringLiteral("Presse-papiers"); }
    QString icon() const override { return QStringLiteral("hello-clipboard-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher dans l'historique…"); }
    QString emptyText() const override { return QStringLiteral("Copiez un élément pour le retrouver ici"); }
    QUrl view() const override {
        return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/ClipboardView.qml"));
    }

    std::vector<Item> items(const QString& query) override;

    Q_INVOKABLE void setTypeFilter(const QString& filter);
    Q_INVOKABLE void cycleTypeFilter();
    Q_INVOKABLE void togglePinSelected();
    Q_INVOKABLE void removeSelected();

    QString typeFilter() const { return m_typeFilter; }
    QString typeFilterLabel() const;

    bool hasSelection() const { return m_hasSelection; }
    QString selectedKind() const { return m_selectedKind; }
    QString selectedTitle() const { return m_selectedTitle; }
    QString selectedDetail() const { return m_selectedDetail; }
    QString selectedDateText() const { return m_selectedDateText; }
    QString selectedSource() const { return m_selectedSource; }
    QString selectedText() const { return m_selectedText; }
    bool selectedLooksLikeCode() const { return m_selectedLooksLikeCode; }
    QString selectedImageUrl() const { return m_selectedImageUrl; }
    QString selectedHexColor() const { return m_selectedHexColor; }
    QStringList selectedFiles() const { return m_selectedFiles; }
    bool selectedPinned() const { return m_selectedPinned; }

    static QString daySectionLabel(double timestamp, bool pinned);
    static QString relativeTime(double timestamp);

signals:
    void typeFilterChanged();
    void selectionInfoChanged();

private:
    void updateSelectionInfo();
    bool matchesFilter(const struct ClipEntry& entry) const;

    ClipboardStore& m_store;
    DataControl& m_dataControl;
    LauncherModel& m_launcher;
    QString m_typeFilter = QStringLiteral("all");

    bool m_hasSelection = false;
    QString m_selectedId;
    QString m_selectedKind;
    QString m_selectedTitle;
    QString m_selectedDetail;
    QString m_selectedDateText;
    QString m_selectedSource;
    QString m_selectedText;
    bool m_selectedLooksLikeCode = false;
    QString m_selectedImageUrl;
    QString m_selectedHexColor;
    QStringList m_selectedFiles;
    bool m_selectedPinned = false;
};

void registerClipboard(ApplicationContext& ctx);

} // namespace hello
