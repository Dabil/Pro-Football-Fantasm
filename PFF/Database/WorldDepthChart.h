#pragma once

#include "App/LoadedWorldContext.h"
#include "GCE/Database/WorldRoster.h"
#include <map>

namespace PffDepthChart
{
using Orders = std::map<std::string, std::vector<std::int64_t>>;

bool isCategory(const std::string& category);
bool isPool(const std::string& category);
std::string individualCategory(const WorldRosterPlayer& player);
std::vector<const WorldRosterPlayer*> orderPlayers(const std::vector<WorldRosterPlayer>& players,
    const std::string& category, const Orders& orders);
unsigned rank(const std::vector<const WorldRosterPlayer*>& ordered, const std::string& category,
    const Orders& orders, std::size_t index);
const WorldRosterPlayer* resolve(const std::vector<WorldRosterPlayer>& players, const Orders& orders,
    const std::string& category, unsigned slot);

Orders load(const LoadedWorldContext& world, std::int64_t team);
void save(const LoadedWorldContext& world, std::int64_t team, const Orders& baseline, const Orders& changes);
}
