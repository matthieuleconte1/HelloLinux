#include <QTest>

#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "features/process/network_info.hpp"
#include "features/process/ports_service.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/desktop_actions.hpp"

using namespace hello;

namespace {

class DummyDesktop : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/sh"); }
    QString terminalName() const override { return QStringLiteral("XTerm"); }
    std::optional<EditorInfo> editor() const override { return std::nullopt; }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString&) override {}
    void openUri(const QString& uri) override { openedUris << uri; }
    void reveal(const QStringList&) override {}
    void runInTerminal(const std::optional<QString>&, const QString&) override {}
    void openWithEditor(const QString&) override {}

    QStringList openedUris;
};

} // namespace

class PortsTest : public QObject {
    Q_OBJECT

private slots:
    void parseFrozenSsOutput() {
        const QString fixture =
            QStringLiteral("State   Recv-Q  Send-Q   Local Address:Port   Peer Address:Port  Process\n"
                           "LISTEN  0       511      127.0.0.1:8080       0.0.0.0:*          "
                           "users:((\"python3\",pid=4321,fd=3))\n"
                           "LISTEN  0       128      [::1]:3000           [::]:*             "
                           "users:((\"node\",pid=1234,fd=20))\n"
                           "LISTEN  0       128      127.0.0.1:3000       0.0.0.0:*          "
                           "users:((\"node\",pid=1234,fd=21))\n"
                           "LISTEN  0       4096     *:5432               *:*                \n"
                           "LISTEN  0       128      0.0.0.0:22           0.0.0.0:*          "
                           "users:((\"sshd\",pid=500,fd=4))\n");

        const auto entries = parseSsOutput(fixture);
        QCOMPARE(entries.size(), std::size_t{4});

        QCOMPARE(entries[0].port, 22);
        QCOMPARE(entries[0].pid, 500);
        QCOMPARE(entries[0].command, QStringLiteral("sshd"));
        QCOMPARE(entries[0].address, QStringLiteral("0.0.0.0"));

        QCOMPARE(entries[1].port, 3000);
        QCOMPARE(entries[1].pid, 1234);
        QCOMPARE(entries[1].command, QStringLiteral("node"));
        QCOMPARE(entries[1].address, QStringLiteral("::1"));

        QCOMPARE(entries[2].port, 5432);
        QCOMPARE(entries[2].pid, 0);
        QCOMPARE(entries[2].command, QStringLiteral("?"));
        QCOMPARE(entries[2].address, QStringLiteral("*"));

        QCOMPARE(entries[3].port, 8080);
        QCOMPARE(entries[3].pid, 4321);
        QCOMPARE(entries[3].command, QStringLiteral("python3"));
        QCOMPARE(entries[3].address, QStringLiteral("127.0.0.1"));
    }

    void portItemsFilteringAndEmptyMessages() {
        Registries registries;
        LauncherModel launcher(registries);
        DummyDesktop desktop;
        ProcessService processes(launcher);
        PortsService ports(launcher, desktop, processes);

        ports.setEntriesForTest({
            {3000, 1234, QStringLiteral("node"), QStringLiteral("127.0.0.1")},
            {8080, 4321, QStringLiteral("python3"), QStringLiteral("::1")},
        });

        const auto all = ports.portItems(QString());
        QCOMPARE(all.size(), std::size_t{2});
        QCOMPARE(all[0].title, QStringLiteral(":3000  ·  node"));
        QCOMPARE(all[1].title, QStringLiteral(":8080  ·  python3"));

        const auto missing = ports.portItems(QStringLiteral("9999"));
        QCOMPARE(missing.size(), std::size_t{1});
        QCOMPARE(missing[0].id, QStringLiteral("ports.none"));
        QCOMPARE(missing[0].title, QStringLiteral("Rien n'écoute sur le port 9999"));
        QCOMPARE(missing[0].kind, ItemKind::Port);

        ports.setEntriesForTest({});
        const auto none = ports.portItems(QString());
        QCOMPARE(none.size(), std::size_t{1});
        QCOMPARE(none[0].title, QStringLiteral("Aucun port en écoute"));
    }

    void parseIpAddrJsonFiltersLoopbackAndDown() {
        const QByteArray json = R"([
            {"ifname": "lo", "flags": ["LOOPBACK", "UP"], "addr_info": [{"local": "127.0.0.1"}]},
            {"ifname": "eth0", "flags": ["BROADCAST", "UP"], "addr_info": [{"local": "192.168.1.42"}]},
            {"ifname": "wlan0", "flags": ["BROADCAST"], "addr_info": [{"local": "10.0.0.5"}]}
        ])";
        const auto addrs = network_info::parseIpAddrJson(json);
        QCOMPARE(addrs.size(), std::size_t{1});
        QCOMPARE(addrs[0].first, QStringLiteral("eth0"));
        QCOMPARE(addrs[0].second, QStringLiteral("192.168.1.42"));
    }
};

QTEST_GUILESS_MAIN(PortsTest)
#include "PortsTest.moc"
