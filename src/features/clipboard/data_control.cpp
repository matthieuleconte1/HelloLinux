#include "features/clipboard/data_control.hpp"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <ranges>
#include <unistd.h>
#include <unordered_map>

#ifdef HELLO_HAVE_WAYLAND_DATA_CONTROL
#include <wayland-client.h>

#include "ext-data-control-v1-client-protocol.h"
#include "wlr-data-control-unstable-v1-client-protocol.h"
#endif

#include "core/settings.hpp"
#include "features/clipboard/clipboard_store.hpp"

namespace hello {

namespace {

constexpr std::int64_t SKIP_OWN_COPY_MS = 600;
constexpr int PIPE_READ_TIMEOUT_MS = 3000;
constexpr qsizetype MAX_CAPTURE_BYTES = 50 * 1024 * 1024;
constexpr int WL_COPY_TIMEOUT_MS = 3000;

constexpr auto TEXT_MIMES = std::to_array<QLatin1StringView>({
    QLatin1StringView("text/plain;charset=utf-8"),
    QLatin1StringView("UTF8_STRING"),
    QLatin1StringView("text/plain"),
    QLatin1StringView("TEXT"),
    QLatin1StringView("STRING"),
});

std::int64_t nowMs() {
    return QDateTime::currentMSecsSinceEpoch();
}

QString pickTextMime(const std::vector<QString>& mimes) {
    for (const QLatin1StringView candidate : TEXT_MIMES) {
        if (std::ranges::any_of(mimes, [&](const QString& m) { return m == candidate; }))
            return QString(candidate);
    }
    return {};
}

bool hasMime(const std::vector<QString>& mimes, QLatin1StringView target) {
    return std::ranges::any_of(mimes, [&](const QString& m) { return m == target; });
}

std::vector<QString> parseFileUriList(const QByteArray& data) {
    const QString text = QString::fromUtf8(data);
    std::vector<QString> files;
    for (const QString& rawLine : text.split(u'\n', Qt::SkipEmptyParts)) {
        const QString line = rawLine.trimmed();
        if (!line.startsWith(QLatin1String("file://"))) continue;
        const QString local = QUrl(line).toLocalFile();
        if (!local.isEmpty()) files.emplace_back(local);
    }
    return files;
}

} // namespace

struct DataControl::Impl {
#ifdef HELLO_HAVE_WAYLAND_DATA_CONTROL
    struct OfferState {
        void* raw = nullptr;
        bool isExt = false;
        std::vector<QString> mimes;
    };

    struct PipeTransfer {
        int fd = -1;
        QString kind;
        QString fallbackTextMime;
        bool fallbackImage = false;
        bool isInitial = false;
        QByteArray buffer;
        QSocketNotifier* notifier = nullptr;
        QTimer* timer = nullptr;

        ~PipeTransfer() { cleanup(); }

        void cleanup() {
            if (notifier) {
                notifier->setEnabled(false);
                notifier->deleteLater();
                notifier = nullptr;
            }
            if (timer) {
                timer->stop();
                timer->deleteLater();
                timer = nullptr;
            }
            if (fd >= 0) {
                ::close(fd);
                fd = -1;
            }
        }
    };

    DataControl* owner = nullptr;
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_seat* seat = nullptr;

    std::uint32_t extManagerName = 0;
    std::uint32_t extManagerVersion = 0;
    std::uint32_t wlrManagerName = 0;
    std::uint32_t wlrManagerVersion = 0;

    ext_data_control_manager_v1* extManager = nullptr;
    ext_data_control_device_v1* extDevice = nullptr;

    zwlr_data_control_manager_v1* wlrManager = nullptr;
    zwlr_data_control_device_v1* wlrDevice = nullptr;

    QSocketNotifier* displayNotifier = nullptr;
    std::unordered_map<void*, std::unique_ptr<OfferState>> pendingOffers;
    std::unique_ptr<OfferState> currentOffer;
    std::unique_ptr<PipeTransfer> transfer;
    bool initialSelection = true;
    bool finished = false;

    void destroyOffer(OfferState* state) {
        if (!state || !state->raw) return;
        if (state->isExt)
            ext_data_control_offer_v1_destroy(static_cast<ext_data_control_offer_v1*>(state->raw));
        else
            zwlr_data_control_offer_v1_destroy(static_cast<zwlr_data_control_offer_v1*>(state->raw));
        state->raw = nullptr;
    }

    void cancelTransfer() {
        if (transfer) {
            transfer->cleanup();
            transfer.reset();
        }
    }

    void beginReceive(OfferState* offer, const QString& mime, const QString& kind,
                      const QString& fallbackTextMime, bool fallbackImage, bool isInitial) {
        cancelTransfer();
        if (!offer || !offer->raw || !display) return;

        std::array<int, 2> fds{-1, -1};
        // O_NONBLOCK uniquement côté lecture : laisser l'écriture bloquante évite qu'une source Qt
        // (Spectacle, Dolphin…) ne tronque les données à la taille du tampon du tube (64 Kio).
        if (::pipe2(fds.data(), O_CLOEXEC) != 0) return;
        if (::fcntl(fds[0], F_SETFL, O_NONBLOCK) != 0) {
            ::close(fds[0]);
            ::close(fds[1]);
            return;
        }

        const QByteArray mimeUtf8 = mime.toUtf8();
        if (offer->isExt) {
            ext_data_control_offer_v1_receive(static_cast<ext_data_control_offer_v1*>(offer->raw),
                                              mimeUtf8.constData(), fds[1]);
        } else {
            zwlr_data_control_offer_v1_receive(static_cast<zwlr_data_control_offer_v1*>(offer->raw),
                                               mimeUtf8.constData(), fds[1]);
        }
        ::close(fds[1]);
        wl_display_flush(display);

        transfer = std::make_unique<PipeTransfer>();
        transfer->fd = fds[0];
        transfer->kind = kind;
        transfer->fallbackTextMime = fallbackTextMime;
        transfer->fallbackImage = fallbackImage;
        transfer->isInitial = isInitial;
        transfer->notifier = new QSocketNotifier(fds[0], QSocketNotifier::Read, owner);
        transfer->timer = new QTimer(owner);
        transfer->timer->setSingleShot(true);
        transfer->timer->setInterval(PIPE_READ_TIMEOUT_MS);

        QObject::connect(transfer->timer, &QTimer::timeout, owner, [this] { cancelTransfer(); });
        QObject::connect(transfer->notifier, &QSocketNotifier::activated, owner, [this] { readPipeChunk(); });
        transfer->timer->start();
    }

    void readPipeChunk() {
        if (!transfer || transfer->fd < 0) return;
        std::array<char, 16384> buf{};
        for (;;) {
            const ssize_t n = ::read(transfer->fd, buf.data(), buf.size());
            if (n > 0) {
                if (transfer->buffer.size() + n > MAX_CAPTURE_BYTES) {
                    cancelTransfer();
                    return;
                }
                transfer->buffer.append(buf.data(), static_cast<qsizetype>(n));
                continue;
            }
            if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
            if (n == -1 && errno == EINTR) continue;

            // EOF ou erreur : on finalise la lecture.
            const QString kind = transfer->kind;
            const QString fallbackMime = transfer->fallbackTextMime;
            const bool fallbackImg = transfer->fallbackImage;
            const bool isInitial = transfer->isInitial;
            QByteArray data = std::move(transfer->buffer);
            cancelTransfer();

            if (n == 0) {
                if (kind == QLatin1String("files") && parseFileUriList(data).empty() && currentOffer) {
                    if (!fallbackMime.isEmpty()) {
                        beginReceive(currentOffer.get(), fallbackMime, QStringLiteral("text"), {},
                                     fallbackImg, isInitial);
                        return;
                    }
                    if (fallbackImg) {
                        beginReceive(currentOffer.get(), QStringLiteral("image/png"), QStringLiteral("image"),
                                     {}, false, isInitial);
                        return;
                    }
                }
                if (kind == QLatin1String("text") && QString::fromUtf8(data).trimmed().isEmpty() &&
                    fallbackImg && currentOffer) {
                    beginReceive(currentOffer.get(), QStringLiteral("image/png"), QStringLiteral("image"), {},
                                 false, isInitial);
                    return;
                }
                owner->handleCaptured(kind, data, isInitial);
            }
            return;
        }
    }

    void handleSelection(void* offerPtr) {
        cancelTransfer();
        if (currentOffer) {
            destroyOffer(currentOffer.get());
            currentOffer.reset();
        }
        if (!offerPtr) {
            initialSelection = false;
            return;
        }

        const auto it = pendingOffers.find(offerPtr);
        if (it == pendingOffers.end()) {
            initialSelection = false;
            return;
        }
        currentOffer = std::move(it->second);
        pendingOffers.erase(it);

        const bool isInitial = initialSelection;
        initialSelection = false;

        if (nowMs() < owner->m_skipUntilMs) return;

        const auto& mimes = currentOffer->mimes;
        if (mimes.empty()) return;
        if (std::ranges::any_of(mimes, &DataControl::isIgnoredMime)) return;

        const QString textMime = pickTextMime(mimes);
        const bool canImage = owner->m_settings.value(QStringLiteral("clipboardImages")).toBool() &&
                              hasMime(mimes, QLatin1StringView("image/png"));
        if (hasMime(mimes, QLatin1StringView("text/uri-list"))) {
            beginReceive(currentOffer.get(), QStringLiteral("text/uri-list"), QStringLiteral("files"),
                         textMime, canImage, isInitial);
        } else if (!textMime.isEmpty()) {
            beginReceive(currentOffer.get(), textMime, QStringLiteral("text"), {}, canImage, isInitial);
        } else if (canImage) {
            beginReceive(currentOffer.get(), QStringLiteral("image/png"), QStringLiteral("image"), {}, false,
                         isInitial);
        }
    }

    void handlePrimarySelection(void* offerPtr) {
        if (!offerPtr) return;
        const auto it = pendingOffers.find(offerPtr);
        if (it != pendingOffers.end()) {
            destroyOffer(it->second.get());
            pendingOffers.erase(it);
        }
    }

    void shutdown() {
        cancelTransfer();
        if (displayNotifier) {
            displayNotifier->setEnabled(false);
            displayNotifier->deleteLater();
            displayNotifier = nullptr;
        }
        if (currentOffer) {
            destroyOffer(currentOffer.get());
            currentOffer.reset();
        }
        for (auto& [ptr, state] : pendingOffers)
            destroyOffer(state.get());
        pendingOffers.clear();

        if (extDevice) {
            ext_data_control_device_v1_destroy(extDevice);
            extDevice = nullptr;
        }
        if (extManager) {
            ext_data_control_manager_v1_destroy(extManager);
            extManager = nullptr;
        }
        if (wlrDevice) {
            zwlr_data_control_device_v1_destroy(wlrDevice);
            wlrDevice = nullptr;
        }
        if (wlrManager) {
            zwlr_data_control_manager_v1_destroy(wlrManager);
            wlrManager = nullptr;
        }
        if (seat) {
            wl_seat_destroy(seat);
            seat = nullptr;
        }
        if (registry) {
            wl_registry_destroy(registry);
            registry = nullptr;
        }
        if (display) {
            wl_display_disconnect(display);
            display = nullptr;
        }
    }

    static void onRegistryGlobal(void* data, wl_registry* reg, std::uint32_t name, const char* iface,
                                 std::uint32_t version) {
        auto* self = static_cast<Impl*>(data);
        if (std::strcmp(iface, wl_seat_interface.name) == 0 && !self->seat) {
            self->seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, 1));
        } else if (std::strcmp(iface, ext_data_control_manager_v1_interface.name) == 0) {
            self->extManagerName = name;
            self->extManagerVersion = version;
        } else if (std::strcmp(iface, zwlr_data_control_manager_v1_interface.name) == 0) {
            self->wlrManagerName = name;
            self->wlrManagerVersion = version;
        }
    }

    static void onRegistryGlobalRemove(void*, wl_registry*, std::uint32_t) {}

    static void onExtOfferMime(void* data, ext_data_control_offer_v1*, const char* mimeType) {
        auto* state = static_cast<OfferState*>(data);
        if (mimeType) state->mimes.emplace_back(QString::fromUtf8(mimeType));
    }

    static void onExtDataOffer(void* data, ext_data_control_device_v1*, ext_data_control_offer_v1* id) {
        auto* self = static_cast<Impl*>(data);
        auto state = std::make_unique<OfferState>();
        state->raw = id;
        state->isExt = true;
        OfferState* rawState = state.get();
        self->pendingOffers.emplace(id, std::move(state));
        static constexpr ext_data_control_offer_v1_listener OFFER_LISTENER = {onExtOfferMime};
        ext_data_control_offer_v1_add_listener(id, &OFFER_LISTENER, rawState);
    }

    static void onExtSelection(void* data, ext_data_control_device_v1*, ext_data_control_offer_v1* id) {
        static_cast<Impl*>(data)->handleSelection(id);
    }

    static void onExtFinished(void* data, ext_data_control_device_v1*) {
        static_cast<Impl*>(data)->finished = true;
    }

    static void onExtPrimarySelection(void* data, ext_data_control_device_v1*,
                                      ext_data_control_offer_v1* id) {
        static_cast<Impl*>(data)->handlePrimarySelection(id);
    }

    static void onWlrOfferMime(void* data, zwlr_data_control_offer_v1*, const char* mimeType) {
        auto* state = static_cast<OfferState*>(data);
        if (mimeType) state->mimes.emplace_back(QString::fromUtf8(mimeType));
    }

    static void onWlrDataOffer(void* data, zwlr_data_control_device_v1*, zwlr_data_control_offer_v1* id) {
        auto* self = static_cast<Impl*>(data);
        auto state = std::make_unique<OfferState>();
        state->raw = id;
        state->isExt = false;
        OfferState* rawState = state.get();
        self->pendingOffers.emplace(id, std::move(state));
        static constexpr zwlr_data_control_offer_v1_listener OFFER_LISTENER = {onWlrOfferMime};
        zwlr_data_control_offer_v1_add_listener(id, &OFFER_LISTENER, rawState);
    }

    static void onWlrSelection(void* data, zwlr_data_control_device_v1*, zwlr_data_control_offer_v1* id) {
        static_cast<Impl*>(data)->handleSelection(id);
    }

    static void onWlrFinished(void* data, zwlr_data_control_device_v1*) {
        static_cast<Impl*>(data)->finished = true;
    }

    static void onWlrPrimarySelection(void* data, zwlr_data_control_device_v1*,
                                      zwlr_data_control_offer_v1* id) {
        static_cast<Impl*>(data)->handlePrimarySelection(id);
    }
#endif
};

DataControl::DataControl(ClipboardStore& store, Settings& settings, QObject* parent)
    : QObject(parent), m_store(store), m_settings(settings) {
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        if (key == QLatin1String("clipboardEnabled")) {
            stop();
            start();
        }
    });
}

DataControl::~DataControl() {
    stop();
}

QString DataControl::backendName() const {
    switch (m_backend) {
    case Backend::ExtDataControl:
        return QStringLiteral("ext-data-control-v1");
    case Backend::WlrDataControl:
        return QStringLiteral("zwlr-data-control-unstable-v1");
    case Backend::WlPaste:
        return QStringLiteral("wl-paste");
    case Backend::None:
        return QStringLiteral("none");
    }
    return QStringLiteral("none");
}

bool DataControl::isIgnoredMime(const QString& mime) {
    const QString lower = mime.trimmed().toLower();
    return lower == QLatin1String("x-kde-passwordmanagerhint") ||
           lower == QLatin1String("application/x-kde-passwordmanagerhint");
}

void DataControl::start() {
    if (m_backend != Backend::None) return;
    if (!m_settings.value(QStringLiteral("clipboardEnabled")).toBool()) return;
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;

    if (startWayland()) return;
    startWlPaste();
}

void DataControl::stop() {
    stopWayland();
    stopWlPaste();
    if (m_backend != Backend::None) {
        m_backend = Backend::None;
        emit backendChanged();
    }
}

void DataControl::skipCurrent() {
    m_skipUntilMs = nowMs() + SKIP_OWN_COPY_MS;
}

bool DataControl::startWayland() {
#ifdef HELLO_HAVE_WAYLAND_DATA_CONTROL
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) return false;
    wl_display* display = wl_display_connect(nullptr);
    if (!display) return false;

    auto impl = std::make_unique<Impl>();
    impl->owner = this;
    impl->display = display;
    impl->registry = wl_display_get_registry(display);
    if (!impl->registry) {
        impl->shutdown();
        return false;
    }

    static constexpr wl_registry_listener REGISTRY_LISTENER = {
        Impl::onRegistryGlobal,
        Impl::onRegistryGlobalRemove,
    };
    wl_registry_add_listener(impl->registry, &REGISTRY_LISTENER, impl.get());
    wl_display_roundtrip(display);

    if (!impl->seat || (impl->extManagerName == 0 && impl->wlrManagerName == 0)) {
        impl->shutdown();
        return false;
    }

    if (impl->extManagerName != 0) {
        impl->extManager = static_cast<ext_data_control_manager_v1*>(
            wl_registry_bind(impl->registry, impl->extManagerName, &ext_data_control_manager_v1_interface,
                             std::min<std::uint32_t>(impl->extManagerVersion, 1)));
        impl->extDevice = ext_data_control_manager_v1_get_data_device(impl->extManager, impl->seat);
        static constexpr ext_data_control_device_v1_listener EXT_DEV_LISTENER = {
            Impl::onExtDataOffer,
            Impl::onExtSelection,
            Impl::onExtFinished,
            Impl::onExtPrimarySelection,
        };
        ext_data_control_device_v1_add_listener(impl->extDevice, &EXT_DEV_LISTENER, impl.get());
        m_backend = Backend::ExtDataControl;
    } else {
        const std::uint32_t ver = std::min<std::uint32_t>(impl->wlrManagerVersion, 2);
        impl->wlrManager = static_cast<zwlr_data_control_manager_v1*>(wl_registry_bind(
            impl->registry, impl->wlrManagerName, &zwlr_data_control_manager_v1_interface, ver));
        impl->wlrDevice = zwlr_data_control_manager_v1_get_data_device(impl->wlrManager, impl->seat);
        static constexpr zwlr_data_control_device_v1_listener WLR_DEV_LISTENER = {
            Impl::onWlrDataOffer,
            Impl::onWlrSelection,
            Impl::onWlrFinished,
            Impl::onWlrPrimarySelection,
        };
        zwlr_data_control_device_v1_add_listener(impl->wlrDevice, &WLR_DEV_LISTENER, impl.get());
        m_backend = Backend::WlrDataControl;
    }

    wl_display_flush(display);
    impl->displayNotifier = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Read, this);
    connect(impl->displayNotifier, &QSocketNotifier::activated, this, [this] {
        if (!m_wayland || !m_wayland->display) return;
        wl_display* d = m_wayland->display;
        while (wl_display_prepare_read(d) != 0) {
            if (wl_display_dispatch_pending(d) < 0 || !m_wayland || m_wayland->finished) {
                stopWayland();
                return;
            }
        }
        if (wl_display_flush(d) == -1 && errno != EAGAIN) {
            wl_display_cancel_read(d);
            stopWayland();
            return;
        }
        if (wl_display_read_events(d) == -1) {
            stopWayland();
            return;
        }
        if (wl_display_dispatch_pending(d) < 0 || !m_wayland || m_wayland->finished) stopWayland();
    });

    m_wayland = std::move(impl);
    emit backendChanged();
    return true;
#else
    return false;
#endif
}

void DataControl::stopWayland() {
#ifdef HELLO_HAVE_WAYLAND_DATA_CONTROL
    if (m_wayland) {
        m_wayland->shutdown();
        m_wayland.reset();
        if (m_backend == Backend::ExtDataControl || m_backend == Backend::WlrDataControl) {
            m_backend = Backend::None;
            emit backendChanged();
        }
    }
#endif
}

bool DataControl::startWlPaste() {
    if (QStandardPaths::findExecutable(QStringLiteral("wl-paste")).isEmpty()) return false;
    m_wlPasteInitial = true;
    m_wlPasteWatch = new QProcess(this);
    m_wlPasteWatch->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_wlPasteWatch, &QProcess::readyReadStandardOutput, this, [this] {
        if (!m_wlPasteWatch) return;
        while (m_wlPasteWatch->canReadLine()) {
            m_wlPasteWatch->readLine();
            if (nowMs() < m_skipUntilMs) continue;
            readFromWlPaste();
        }
    });
    m_wlPasteWatch->start(QStringLiteral("wl-paste"),
                          {QStringLiteral("--watch"), QStringLiteral("sh"), QStringLiteral("-c"),
                           QStringLiteral("cat >/dev/null; echo")});
    if (!m_wlPasteWatch->waitForStarted(1000)) {
        m_wlPasteWatch->deleteLater();
        m_wlPasteWatch = nullptr;
        return false;
    }
    m_backend = Backend::WlPaste;
    emit backendChanged();
    return true;
}

void DataControl::stopWlPaste() {
    if (!m_wlPasteWatch) return;
    m_wlPasteWatch->terminate();
    if (!m_wlPasteWatch->waitForFinished(300)) m_wlPasteWatch->kill();
    m_wlPasteWatch->deleteLater();
    m_wlPasteWatch = nullptr;
}

void DataControl::readFromWlPaste() {
    const bool isInitial = m_wlPasteInitial;
    m_wlPasteInitial = false;

    auto* listProc = new QProcess(this);
    connect(
        listProc, &QProcess::finished, this, [this, listProc, isInitial](int exitCode, QProcess::ExitStatus) {
            const QByteArray raw = listProc->readAllStandardOutput();
            listProc->deleteLater();
            if (exitCode != 0) return;

            std::vector<QString> mimes;
            for (const QString& line : QString::fromUtf8(raw).split(u'\n', Qt::SkipEmptyParts)) {
                const QString t = line.trimmed();
                if (!t.isEmpty()) mimes.emplace_back(t);
            }
            if (mimes.empty() || std::ranges::any_of(mimes, &DataControl::isIgnoredMime)) return;

            auto fetchImage = [this, isInitial]() {
                auto* imgProc = new QProcess(this);
                connect(imgProc, &QProcess::finished, this,
                        [this, imgProc, isInitial](int imgCode, QProcess::ExitStatus) {
                            const QByteArray imgData = imgProc->readAllStandardOutput();
                            imgProc->deleteLater();
                            if (imgCode == 0) handleCaptured(QStringLiteral("image"), imgData, isInitial);
                        });
                imgProc->start(QStringLiteral("wl-paste"),
                               {QStringLiteral("-n"), QStringLiteral("-t"), QStringLiteral("image/png")});
            };

            auto fetch = [this, isInitial, fetchImage](const QString& mime, const QString& kind,
                                                       const QString& fallbackMime, bool fallbackImg) {
                auto* proc = new QProcess(this);
                connect(proc, &QProcess::finished, this,
                        [this, proc, kind, fallbackMime, fallbackImg, isInitial,
                         fetchImage](int code, QProcess::ExitStatus) {
                            const QByteArray data = proc->readAllStandardOutput();
                            proc->deleteLater();
                            if (code != 0) return;
                            if (kind == QLatin1String("files") && parseFileUriList(data).empty()) {
                                if (!fallbackMime.isEmpty()) {
                                    auto* fb = new QProcess(this);
                                    connect(fb, &QProcess::finished, this,
                                            [this, fb, fallbackImg, isInitial,
                                             fetchImage](int fbCode, QProcess::ExitStatus) {
                                                const QByteArray fbData = fb->readAllStandardOutput();
                                                fb->deleteLater();
                                                if (fbCode != 0) return;
                                                if (QString::fromUtf8(fbData).trimmed().isEmpty() &&
                                                    fallbackImg) {
                                                    fetchImage();
                                                    return;
                                                }
                                                handleCaptured(QStringLiteral("text"), fbData, isInitial);
                                            });
                                    fb->start(QStringLiteral("wl-paste"),
                                              {QStringLiteral("-n"), QStringLiteral("-t"), fallbackMime});
                                    return;
                                }
                                if (fallbackImg) {
                                    fetchImage();
                                    return;
                                }
                            }
                            if (kind == QLatin1String("text") &&
                                QString::fromUtf8(data).trimmed().isEmpty() && fallbackImg) {
                                fetchImage();
                                return;
                            }
                            handleCaptured(kind, data, isInitial);
                        });
                proc->start(QStringLiteral("wl-paste"), {QStringLiteral("-n"), QStringLiteral("-t"), mime});
            };

            const QString textMime = pickTextMime(mimes);
            const bool canImage = m_settings.value(QStringLiteral("clipboardImages")).toBool() &&
                                  hasMime(mimes, QLatin1StringView("image/png"));
            if (hasMime(mimes, QLatin1StringView("text/uri-list"))) {
                fetch(QStringLiteral("text/uri-list"), QStringLiteral("files"), textMime, canImage);
            } else if (!textMime.isEmpty()) {
                fetch(textMime, QStringLiteral("text"), {}, canImage);
            } else if (canImage) {
                fetchImage();
            }
        });
    listProc->start(QStringLiteral("wl-paste"), {QStringLiteral("--list-types")});
}

void DataControl::handleCaptured(const QString& kind, const QByteArray& data, bool isInitial) {
    if (m_backend == Backend::None || !m_settings.value(QStringLiteral("clipboardEnabled")).toBool()) return;
    if (nowMs() < m_skipUntilMs) return;

    if (kind == QLatin1String("files")) {
        auto files = parseFileUriList(data);
        if (files.empty()) return;
        if (isInitial && !m_store.entries().empty() &&
            m_store.entries().front().kind == ClipEntry::Kind::Files &&
            m_store.entries().front().files == files)
            return;
        m_store.addFiles(std::move(files));
    } else if (kind == QLatin1String("text")) {
        const QString text = QString::fromUtf8(data);
        if (text.trimmed().isEmpty()) return;
        if (isInitial && !m_store.entries().empty() &&
            m_store.entries().front().kind == ClipEntry::Kind::Text && m_store.entries().front().text == text)
            return;
        m_store.addText(text);
    } else if (kind == QLatin1String("image")) {
        if (data.isEmpty()) return;
        if (isInitial && !m_store.entries().empty() &&
            m_store.entries().front().kind == ClipEntry::Kind::Image) {
            QFile existing(m_store.entries().front().imagePath(m_store.clipDir()));
            if (existing.open(QIODevice::ReadOnly) && existing.readAll() == data) return;
        }
        m_store.addImage(data);
    }
}

bool DataControl::wlCopy(const QByteArray& data, const QString& mime) {
    const QString exe = QStandardPaths::findExecutable(QStringLiteral("wl-copy"));
    if (exe.isEmpty()) return false;

    QStringList args;
    if (!mime.isEmpty()) args << QStringLiteral("-t") << mime;

    skipCurrent();
    QProcess proc;
    proc.start(exe, args);
    if (!proc.waitForStarted(1000)) return false;
    proc.write(data);
    proc.closeWriteChannel();
    if (!proc.waitForFinished(WL_COPY_TIMEOUT_MS)) {
        proc.kill();
        return false;
    }
    if (proc.exitCode() != 0) return false;
    skipCurrent();
    return true;
}

bool DataControl::copyText(const QString& text) {
    if (wlCopy(text.toUtf8())) return true;
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        skipCurrent();
        cb->setText(text);
        return true;
    }
    return false;
}

bool DataControl::copyFiles(const std::vector<QString>& paths) {
    if (paths.empty()) return false;
    QStringList uris;
    QList<QUrl> urls;
    uris.reserve(static_cast<qsizetype>(paths.size()));
    urls.reserve(static_cast<qsizetype>(paths.size()));
    for (const QString& p : paths) {
        const QUrl url = QUrl::fromLocalFile(p);
        urls.append(url);
        uris.append(QString::fromUtf8(url.toEncoded()));
    }
    if (wlCopy(uris.join(QStringLiteral("\r\n")).toUtf8(), QStringLiteral("text/uri-list"))) return true;
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        skipCurrent();
        auto* mime = new QMimeData;
        mime->setUrls(urls);
        cb->setMimeData(mime);
        return true;
    }
    return false;
}

bool DataControl::copyImage(const QString& imagePath) {
    QFile file(imagePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = file.readAll();
    if (wlCopy(bytes, QStringLiteral("image/png"))) return true;
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        QImage img;
        if (img.loadFromData(bytes, "PNG")) {
            skipCurrent();
            cb->setImage(img);
            return true;
        }
    }
    return false;
}

std::optional<QString> DataControl::ydotoolSocket() {
    const std::array<QString, 3> candidates = {
        qEnvironmentVariable("YDOTOOL_SOCKET"),
        QStringLiteral("/run/user/%1/.ydotool_socket").arg(static_cast<qulonglong>(::getuid())),
        QStringLiteral("/tmp/.ydotool_socket"),
    };
    for (const QString& candidate : candidates) {
        if (!candidate.isEmpty() && QFileInfo::exists(candidate)) return candidate;
    }
    return std::nullopt;
}

bool DataControl::canPaste() const {
    return m_settings.value(QStringLiteral("pasteOnEnter")).toBool() &&
           !QStandardPaths::findExecutable(QStringLiteral("ydotool")).isEmpty() &&
           ydotoolSocket().has_value();
}

bool DataControl::pasteFrontmost(int delayMs) {
    if (!canPaste()) return false;
    const auto socket = ydotoolSocket();
    if (!socket) return false;

    const QString socketPath = *socket;
    QTimer::singleShot(delayMs, this, [socketPath] {
        QProcess proc;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("YDOTOOL_SOCKET"), socketPath);
        proc.setProcessEnvironment(env);
        proc.setProgram(QStringLiteral("ydotool"));
        // 29 = Ctrl gauche, 47 = V (codes evdev)
        proc.setArguments({QStringLiteral("key"), QStringLiteral("29:1"), QStringLiteral("47:1"),
                           QStringLiteral("47:0"), QStringLiteral("29:0")});
        proc.startDetached();
    });
    return true;
}

bool DataControl::insertText(const QString& text) {
    copyText(text);
    return pasteFrontmost();
}

void DataControl::revealFiles(const std::vector<QString>& paths) const {
    if (paths.empty()) return;
    QStringList uris;
    uris.reserve(static_cast<qsizetype>(paths.size()));
    for (const QString& p : paths)
        uris.append(QString::fromUtf8(QUrl::fromLocalFile(p).toEncoded()));

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
            QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
        msg << uris << QString();
        const QDBusMessage reply = bus.call(msg, QDBus::Block, 2000);
        if (reply.type() != QDBusMessage::ErrorMessage) return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(paths.front()).absolutePath()));
}

} // namespace hello
