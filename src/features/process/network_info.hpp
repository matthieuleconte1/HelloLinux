#pragma once

#include <QByteArray>
#include <QString>
#include <utility>
#include <vector>

#include "core/item.hpp"

namespace hello {

class LauncherModel;

namespace network_info {

std::vector<std::pair<QString, QString>> parseIpAddrJson(const QByteArray& json);
std::vector<std::pair<QString, QString>> localAddresses();
std::vector<Item> ipItems(LauncherModel& launcher);

} // namespace network_info

} // namespace hello
