#include "features/process/network_info.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSysInfo>

#include "core/launcher_model.hpp"

namespace hello::network_info {

std::vector<std::pair<QString, QString>> parseIpAddrJson(const QByteArray& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isArray()) return {};

    std::vector<std::pair<QString, QString>> out;
    for (const QJsonValue& ifaceVal : doc.array()) {
        if (!ifaceVal.isObject()) continue;
        const QJsonObject iface = ifaceVal.toObject();
        bool isLoopback = false;
        bool isUp = false;
        for (const QJsonValue& f : iface.value(QStringLiteral("flags")).toArray()) {
            const QString flag = f.toString();
            if (flag == QLatin1String("LOOPBACK")) isLoopback = true;
            if (flag == QLatin1String("UP")) isUp = true;
        }
        if (isLoopback || !isUp) continue;
        const QString ifname = iface.value(QStringLiteral("ifname")).toString(QStringLiteral("?"));
        for (const QJsonValue& addrVal : iface.value(QStringLiteral("addr_info")).toArray()) {
            if (!addrVal.isObject()) continue;
            const QString local = addrVal.toObject().value(QStringLiteral("local")).toString();
            if (!local.isEmpty()) out.emplace_back(ifname, local);
        }
    }
    return out;
}

std::vector<std::pair<QString, QString>> localAddresses() {
    QProcess proc;
    proc.start(QStringLiteral("ip"), {QStringLiteral("-j"), QStringLiteral("-4"), QStringLiteral("addr")});
    if (!proc.waitForFinished(2000) || proc.exitCode() != 0) return {};
    return parseIpAddrJson(proc.readAllStandardOutput());
}

std::vector<Item> ipItems(LauncherModel& launcher) {
    const auto addrs = localAddresses();
    std::vector<Item> out;
    out.reserve(addrs.size() + 1);

    auto makeCopy = [&launcher](const QString& value) {
        return [&launcher, value] {
            emit launcher.copyRequested(value);
            emit launcher.requestHide(false);
        };
    };

    for (const auto& [iface, addr] : addrs) {
        Item item;
        item.id = QStringLiteral("ip:") + iface;
        item.title = addr;
        item.subtitle = QStringLiteral("Adresse locale · %1").arg(iface);
        item.icon = Icon::symbol(QStringLiteral("hello-network-symbolic"), QStringLiteral("#3584E4"));
        item.kind = ItemKind::Command;
        item.accessory = QStringLiteral("IP");
        item.primary = Action{QStringLiteral("Copier"), makeCopy(addr)};
        item.copyText = addr;
        out.emplace_back(std::move(item));
    }

    const QString host = QSysInfo::machineHostName();
    Item hostItem;
    hostItem.id = QStringLiteral("ip.host");
    hostItem.title = host;
    hostItem.subtitle = QStringLiteral("Nom d'hôte");
    hostItem.icon = Icon::symbol(QStringLiteral("hello-computer-symbolic"));
    hostItem.kind = ItemKind::Command;
    hostItem.primary = Action{QStringLiteral("Copier"), makeCopy(host)};
    hostItem.copyText = host;
    out.emplace_back(std::move(hostItem));
    return out;
}

} // namespace hello::network_info
