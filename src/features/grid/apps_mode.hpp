#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <optional>
#include <vector>

#include "core/item.hpp"
#include "core/registries.hpp"

namespace hello {

class AppIndex;
class ApplicationContext;
class DesktopActions;
class LauncherModel;
class Settings;
class Usage;

// Mode « apps » : grille paginée de toutes les applications, view host C++ exposé à QML (« AppsGrid »).
class AppsMode : public Mode {
    Q_OBJECT
    Q_PROPERTY(int columns READ columns NOTIFY layoutChanged)
    Q_PROPERTY(int rows READ rows NOTIFY layoutChanged)
    Q_PROPERTY(int appsPerPage READ appsPerPage NOTIFY layoutChanged)
    Q_PROPERTY(int targetWidth READ targetWidth NOTIFY layoutChanged)
    Q_PROPERTY(int targetHeight READ targetHeight NOTIFY layoutChanged)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY stateChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY stateChanged)
    Q_PROPERTY(int currentPage READ currentPage NOTIFY stateChanged)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY pagesChanged)

public:
    Q_INVOKABLE bool turnPage(int delta);
    Q_INVOKABLE void goToPage(int page);
    Q_INVOKABLE void moveHorizontal(int delta);
    Q_INVOKABLE void moveVertical(int delta);
    Q_INVOKABLE void activateAt(int index);
    Q_INVOKABLE bool handleWheel(double dx, double dy, bool isPixel);
    Q_INVOKABLE void setScreenSize(int width, int height);

signals:
    void layoutChanged();
    void stateChanged();
    void pagesChanged();

public:
    AppsMode(AppIndex& apps, Usage& usage, Settings& settings, LauncherModel& launcher,
             DesktopActions& desktop, QObject* parent = nullptr);

    // Valeurs de settings.py (PANEL_SIZES / grid_columns) et ui.py (target_size / _app_grid).
    static QSize panelDimensions(const QString& panelSize);
    static QSize expandedPanelSize(const QSize& base, const QSize& screenSize);
    static int gridColumns(const QString& panelSize);
    static QSize gridDimensions(int width, int height);

    void setViewportSize(int width, int height);
    bool handleWheelAt(double dx, double dy, bool isPixel, qint64 nowMs);

    QString id() const override { return QStringLiteral("apps"); }
    QString title() const override { return QStringLiteral("Applications"); }
    QString icon() const override { return QStringLiteral("hello-apps-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher une application…"); }
    QString emptyText() const override { return QStringLiteral("Aucune application"); }
    QUrl view() const override;
    std::vector<Item> items(const QString& query) override;

    int columns() const { return m_columns; }
    int rows() const { return m_rows; }
    int appsPerPage() const { return m_columns * m_rows; }
    int targetWidth() const { return m_targetWidth; }
    int targetHeight() const { return m_targetHeight; }
    int itemCount() const;
    int pageCount() const;
    int currentPage() const;
    QVariantList pages() const { return m_pages; }

private:
    void updateLayoutFromSettings();
    void applyGridDimensions(int columns, int rows);
    void rebuildPages();
    void resetWheelState();
    bool isActive() const;

    AppIndex& m_apps;
    Usage& m_usage;
    Settings& m_settings;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;

    int m_columns = 5;
    int m_rows = 3;
    int m_targetWidth = 760;
    int m_targetHeight = 480;
    QSize m_screenSize;
    QVariantList m_pages;
    QElapsedTimer m_wheelClock;
    double m_wheelAccum = 0.0;
    qint64 m_lastWheelMs = -1;
    qint64 m_wheelCooldownUntilMs = -1;
    // Sens (±1 page) du geste pavé tactile qui a déjà tourné sa page.
    std::optional<int> m_spentGesture;
};

void registerAppsGrid(ApplicationContext& ctx);

} // namespace hello
