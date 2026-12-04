#include "features/colors/color_mode.hpp"

#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <memory>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/paths.hpp"
#include "features/clipboard/data_control.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr int PICK_DELAY_MS = 150;

QString formatsSearchText(const StoredColor& c) {
    QString out;
    for (const ColorFormat& f : c.formats()) {
        if (!out.isEmpty()) out += u' ';
        out += f.value;
    }
    return fuzzy::fold(out);
}

QVariantList formatsToVariant(const StoredColor& c) {
    QVariantList list;
    const auto fmts = c.formats();
    list.reserve(static_cast<qsizetype>(fmts.size()));
    for (const ColorFormat& f : fmts) {
        QVariantMap row;
        row.insert(QStringLiteral("name"), f.name);
        row.insert(QStringLiteral("value"), f.value);
        list.append(row);
    }
    return list;
}

} // namespace

ColorMode::ColorMode(ColorStore& store, ColorPicker& picker, DataControl& dataControl,
                     LauncherModel& launcher, QObject* parent)
    : Mode(parent), m_store(store), m_picker(picker), m_dataControl(dataControl), m_launcher(launcher) {
    connect(&m_store, &ColorStore::colorsChanged, this, [this] {
        emit itemsChanged();
        updateSelectionInfo();
    });
    connect(&m_launcher, &LauncherModel::selectedChanged, this, &ColorMode::updateSelectionInfo);
    connect(&m_launcher, &LauncherModel::modeChanged, this, &ColorMode::updateSelectionInfo);
}

void ColorMode::pickColor() {
    emit m_launcher.requestHide(false);
    QTimer::singleShot(PICK_DELAY_MS, this, [this] {
        m_picker.pick([this](std::optional<std::array<double, 3>> rgb) {
            if (!rgb) return;
            const StoredColor stored = m_store.add((*rgb)[0], (*rgb)[1], (*rgb)[2]);
            m_dataControl.copyText(stored.hex());
            emit m_launcher.requestShow();
            if (m_launcher.mode() != QLatin1String("colors"))
                m_launcher.enter(QStringLiteral("colors"));
            else
                m_launcher.setQuery(QString());
            m_launcher.select(1);
            m_launcher.showFlash(QStringLiteral("%1 copié dans le presse-papiers").arg(stored.hex()));
        });
    });
}

void ColorMode::copyFormat(const QString& value) {
    copyAndClose(value);
}

void ColorMode::copyAndClose(const QString& value) {
    m_dataControl.copyText(value);
    emit m_launcher.requestHide(false);
}

std::vector<Item> ColorMode::items(const QString& query) {
    const QString trimmed = query.trimmed();
    const QString q = fuzzy::fold(trimmed);

    std::vector<Item> out;
    out.reserve(m_store.items().size() + 2);

    Item pick;
    pick.id = QStringLiteral("pick");
    pick.title = QStringLiteral("Choisir une couleur à l'écran");
    pick.subtitle = QStringLiteral("Ouvre la pipette du bureau");
    pick.icon = Icon::symbol(QStringLiteral("hello-eyedropper-symbolic"), QStringLiteral("#E01B7A"));
    pick.kind = ItemKind::Command;
    pick.primary = Action{QStringLiteral("Choisir"), [this] { pickColor(); }};
    out.emplace_back(std::move(pick));

    // Si la requête est déjà un code couleur valide absent de l'historique, proposer sa conversion directe.
    m_liveParsed = trimmed.isEmpty() ? std::nullopt : StoredColor::parse(trimmed);
    if (m_liveParsed) {
        const QString parsedHex = m_liveParsed->hex();
        const bool alreadyStored =
            std::ranges::any_of(m_store.items(), [&](const StoredColor& c) { return c.hex() == parsedHex; });
        if (!alreadyStored) {
            m_liveParsed->id = QStringLiteral("parsed");
            const QString hexVal = m_liveParsed->hex();
            const QString rgbVal = m_liveParsed->rgb();
            const QString hslVal = m_liveParsed->hsl();
            Item live;
            live.id = QStringLiteral("parsed");
            live.title = hexVal;
            live.subtitle = rgbVal;
            live.accessory = QStringLiteral("Conversion");
            live.icon = Icon::symbol(QStringLiteral("hello-palette-symbolic"), hexVal);
            live.kind = ItemKind::Color;
            live.copyText = hexVal;
            live.primary = Action{QStringLiteral("Copier HEX"), [this, hexVal] { copyAndClose(hexVal); }};
            live.secondary = Action{QStringLiteral("Copier RGB"), [this, rgbVal] { copyAndClose(rgbVal); }};
            live.tertiary = Action{QStringLiteral("Copier HSL"), [this, hslVal] { copyAndClose(hslVal); }};
            out.emplace_back(std::move(live));
        } else {
            m_liveParsed.reset();
        }
    }

    for (const StoredColor& color : m_store.items()) {
        if (!q.isEmpty() && !formatsSearchText(color).contains(q)) continue;
        const QString colorId = color.id;
        const QString hexVal = color.hex();
        const QString rgbVal = color.rgb();
        const QString hslVal = color.hsl();

        Item item;
        item.id = colorId;
        item.title = hexVal;
        item.subtitle = rgbVal;
        item.icon = Icon::symbol(QStringLiteral("hello-palette-symbolic"), hexVal);
        item.kind = ItemKind::Color;
        item.copyText = hexVal;
        item.primary = Action{QStringLiteral("Copier HEX"), [this, hexVal] { copyAndClose(hexVal); }};
        item.secondary = Action{QStringLiteral("Copier RGB"), [this, rgbVal] { copyAndClose(rgbVal); }};
        item.tertiary = Action{QStringLiteral("Copier HSL"), [this, hslVal] { copyAndClose(hslVal); }};
        item.remove = Action{QStringLiteral("Supprimer"), [this, colorId] { m_store.remove(colorId); }};
        out.emplace_back(std::move(item));
    }
    return out;
}

void ColorMode::updateSelectionInfo() {
    if (m_launcher.mode() != QLatin1String("colors")) {
        if (m_hasSelectedColor) {
            m_hasSelectedColor = false;
            m_selectedHex.clear();
            m_selectedFormats.clear();
            emit selectionInfoChanged();
        }
        return;
    }

    const Item* item = m_launcher.selectedItem();
    const StoredColor* color = nullptr;
    if (item) {
        if (item->id == QLatin1String("parsed") && m_liveParsed)
            color = &*m_liveParsed;
        else
            color = m_store.findById(item->id);
    }

    if (!color) {
        if (m_hasSelectedColor) {
            m_hasSelectedColor = false;
            m_selectedHex.clear();
            m_selectedFormats.clear();
            emit selectionInfoChanged();
        }
        return;
    }

    m_hasSelectedColor = true;
    m_selectedHex = color->hex();
    m_selectedFormats = formatsToVariant(*color);
    emit selectionInfoChanged();
}

void registerColors(ApplicationContext& ctx) {
    auto& store =
        ctx.addService(std::make_unique<ColorStore>(Paths::dataDir() + QStringLiteral("/colors.json")));
    auto& picker = ctx.addService(std::make_unique<ColorPicker>());
    auto& dataControl = ctx.service<DataControl>();

    auto* mode = new ColorMode(store, picker, dataControl, ctx.launcher());
    ctx.registries().addMode(mode);
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "ColorHost", mode);

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.pick"),
        .title = QStringLiteral("Pipette de couleur"),
        .subtitle = QStringLiteral("Capturer une couleur n'importe où à l'écran"),
        .keywords = QStringLiteral("color picker couleur pipette eyedropper hex rgb"),
        .icon = Icon::symbol(QStringLiteral("hello-eyedropper-symbolic"), QStringLiteral("#E01B7A")),
        .action = [mode] { mode->pickColor(); },
        .suggested = true,
        .actionTitle = QStringLiteral("Choisir"),
        .secondary = Action{QStringLiteral("Historique des couleurs"),
                            [&ctx] { ctx.launcher().enter(QStringLiteral("colors")); }},
    });

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.colors"),
        .title = QStringLiteral("Historique des couleurs"),
        .subtitle = QStringLiteral("Couleurs capturées et conversions"),
        .keywords = QStringLiteral("color couleur historique hex palette"),
        .icon = Icon::symbol(QStringLiteral("hello-palette-symbolic"), QStringLiteral("#E01B7A")),
        .action = [&ctx] { ctx.launcher().enter(QStringLiteral("colors")); },
        .suggested = false,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
