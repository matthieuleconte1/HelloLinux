#include <QTest>

#include "system/hotkey.hpp"

using hello::Hotkey;

// Cas de hotkey.py : qt_key, key_label, label.
class HotkeyTest : public QObject {
    Q_OBJECT

private slots:
    void qtKeyCodes() {
        QCOMPARE(Hotkey::qtKey(u"ALT+space"), std::optional<int>(0x08000020));
        QCOMPARE(Hotkey::qtKey(u"LOGO+space"), std::optional<int>(0x10000020));
        QCOMPARE(Hotkey::qtKey(u"CTRL+space"), std::optional<int>(0x04000020));
        QCOMPARE(Hotkey::qtKey(u"LOGO+r"), std::optional<int>(0x10000052));
        QCOMPARE(Hotkey::qtKey(u"CTRL+ALT+space"), std::optional<int>(0x0C000020));
        QCOMPARE(Hotkey::qtKey(u"shift+1"), std::optional<int>(0x02000031));
    }

    void qtKeyRejectsUnknown() {
        QCOMPARE(Hotkey::qtKey(u"ALT+F1"), std::nullopt);
        QCOMPARE(Hotkey::qtKey(u"HYPER+a"), std::nullopt);
        QCOMPARE(Hotkey::qtKey(u""), std::nullopt);
    }

    void keyLabels() {
        QCOMPARE(Hotkey::keyLabel(0x08000020), QStringLiteral("Alt Espace"));
        QCOMPARE(Hotkey::keyLabel(0x10000052), QStringLiteral("Meta R"));
        QCOMPARE(Hotkey::keyLabel(0x0C000020), QStringLiteral("Ctrl Alt Espace"));
        QCOMPARE(Hotkey::keyLabel(0x12000041), QStringLiteral("Meta Maj A"));
    }

    void choiceLabels() {
        QCOMPARE(Hotkey::label(u"ALT+space"), QStringLiteral("Alt Espace"));
        QCOMPARE(Hotkey::label(u"LOGO+r"), QStringLiteral("Super R"));
        QCOMPARE(Hotkey::label(u"CTRL+x"), QStringLiteral("CTRL+x"));
        QCOMPARE(Hotkey::CHOICES.size(), std::size_t{5});
    }
};

QTEST_GUILESS_MAIN(HotkeyTest)
#include "HotkeyTest.moc"
