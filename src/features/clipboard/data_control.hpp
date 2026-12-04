#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

class QProcess;
class QSocketNotifier;

struct wl_display;
struct wl_registry;
struct wl_seat;

namespace hello {

class ClipboardStore;
class Settings;

// Surveillance du presse-papiers Wayland (ext-data-control-v1, repli zwlr-data-control-unstable-v1,
// dernier recours wl-paste --watch), copie et collage via ydotool.
class DataControl : public QObject {
    Q_OBJECT

public:
    enum class Backend { None, ExtDataControl, WlrDataControl, WlPaste };

    DataControl(ClipboardStore& store, Settings& settings, QObject* parent = nullptr);
    ~DataControl() override;

    void start();
    void stop();
    void skipCurrent();

    Backend backend() const { return m_backend; }
    QString backendName() const;

    bool copyText(const QString& text);
    bool copyFiles(const std::vector<QString>& paths);
    bool copyImage(const QString& imagePath);

    bool canPaste() const;
    bool pasteFrontmost(int delayMs = 180);
    bool insertText(const QString& text);
    void revealFiles(const std::vector<QString>& paths) const;

    static std::optional<QString> ydotoolSocket();
    static bool isIgnoredMime(const QString& mime);

signals:
    void backendChanged();

private:
    struct Impl;

    bool startWayland();
    void stopWayland();
    bool startWlPaste();
    void stopWlPaste();
    void readFromWlPaste();
    void handleCaptured(const QString& kind, const QByteArray& data, bool isInitial);

    bool wlCopy(const QByteArray& data, const QString& mime = {});

    ClipboardStore& m_store;
    Settings& m_settings;
    Backend m_backend = Backend::None;
    std::int64_t m_skipUntilMs = 0;
    std::unique_ptr<Impl> m_wayland;
    QProcess* m_wlPasteWatch = nullptr;
    bool m_wlPasteInitial = true;
};

} // namespace hello
