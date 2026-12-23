#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace swmp {

struct StationStockItem {
    std::string name;
    int32_t     unitCount = 0;
    bool        isShip = false;
};

struct StationStockDelta {
    std::string name;
    int32_t     countDelta = 0;
    bool        isShip = false;
};

struct HangarShipRecord {
    void*       ship = nullptr;
    uint32_t    existingNetId = 0;
    std::string hullTemplate;
    std::string pilotId;
    bool        isDocked = false;
};

struct HangarReconcileAction {
    void*       ship = nullptr;
    uint32_t    assignedNetId = 0;
    std::string hullTemplate;
    std::string pilotId;
    bool        renameToNetId = false;
    bool        clearStaleTag = false;
};

inline std::string ShopLowerKey(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::vector<StationStockDelta> ComputeStationStockDelta(
    const std::vector<StationStockItem>& before,
    const std::vector<StationStockItem>& after) {
    using Key = std::pair<bool, std::string>;
    struct Agg {
        std::string displayName;
        int32_t     beforeCount = 0;
        int32_t     afterCount = 0;
    };
    std::map<Key, Agg> agg;
    for (const auto& item : before) {
        if (item.name.empty() || item.unitCount <= 0) continue;
        auto& entry = agg[{ item.isShip, ShopLowerKey(item.name) }];
        if (entry.displayName.empty()) entry.displayName = item.name;
        entry.beforeCount += item.unitCount;
    }
    for (const auto& item : after) {
        if (item.name.empty() || item.unitCount <= 0) continue;
        auto& entry = agg[{ item.isShip, ShopLowerKey(item.name) }];
        entry.displayName = item.name;
        entry.afterCount += item.unitCount;
    }
    std::vector<StationStockDelta> deltas;
    for (const auto& [key, entry] : agg) {
        const int32_t diff = entry.afterCount - entry.beforeCount;
        if (diff != 0) {
            deltas.push_back({ entry.displayName, diff, key.first });
        }
    }
    return deltas;
}

inline void ApplyDeltaToStockSnapshot(std::vector<StationStockItem>& snapshot,
                                      const std::vector<StationStockDelta>& appliedDeltas) {
    if (appliedDeltas.empty()) return;
    using Key = std::pair<bool, std::string>;
    struct Agg {
        std::string displayName;
        int32_t     count = 0;
    };
    std::map<Key, Agg> agg;
    for (const auto& item : snapshot) {
        if (item.name.empty() || item.unitCount <= 0) continue;
        auto& entry = agg[{ item.isShip, ShopLowerKey(item.name) }];
        if (entry.displayName.empty()) entry.displayName = item.name;
        entry.count += item.unitCount;
    }
    for (const auto& d : appliedDeltas) {
        if (d.name.empty() || d.countDelta == 0) continue;
        auto& entry = agg[{ d.isShip, ShopLowerKey(d.name) }];
        if (entry.displayName.empty()) entry.displayName = d.name;
        entry.count = (std::max)(0, entry.count + d.countDelta);
    }
    snapshot.clear();
    snapshot.reserve(agg.size());
    for (const auto& [key, entry] : agg) {
        if (entry.count > 0) {
            snapshot.push_back({ entry.displayName, entry.count, key.first });
        }
    }
}

inline std::vector<HangarReconcileAction> ReconcileHangarNetIds(
    uint32_t baseNetId,
    const std::vector<HangarShipRecord>& ships,
    std::unordered_map<std::string, uint32_t>& pilotToNetId) {
    const uint32_t minId = baseNetId + 1u;
    const uint32_t maxId = baseNetId + 6u;
    auto inRange = [minId, maxId](uint32_t id) { return id >= minId && id <= maxId; };

    std::vector<HangarReconcileAction> actions;
    actions.reserve(ships.size());
    std::unordered_set<uint32_t> usedIds;
    std::vector<size_t> needAssign;

    for (size_t i = 0; i < ships.size(); ++i) {
        const auto& rec = ships[i];
        HangarReconcileAction act{};
        act.ship = rec.ship;
        act.hullTemplate = rec.hullTemplate;
        act.pilotId = rec.pilotId;

        if (rec.pilotId.empty()) {
            if (inRange(rec.existingNetId)) {
                act.clearStaleTag = true;
                act.assignedNetId = rec.existingNetId;
            }
        } else if (inRange(rec.existingNetId) && usedIds.insert(rec.existingNetId).second) {
            act.assignedNetId = rec.existingNetId;
        } else {
            needAssign.push_back(i);
        }
        actions.push_back(std::move(act));
    }

    for (size_t idx : needAssign) {
        auto& act = actions[idx];
        uint32_t chosen = 0u;
        const std::string pKey = ShopLowerKey(act.pilotId);
        auto pit = pilotToNetId.find(pKey);
        if (pit != pilotToNetId.end() && inRange(pit->second) && usedIds.find(pit->second) == usedIds.end()) {
            chosen = pit->second;
        } else {
            for (uint32_t cand = minId; cand <= maxId; ++cand) {
                if (usedIds.find(cand) == usedIds.end()) {
                    chosen = cand;
                    break;
                }
            }
        }
        if (chosen != 0u) {
            usedIds.insert(chosen);
            act.assignedNetId = chosen;
            act.renameToNetId = true;
        }
    }

    for (const auto& act : actions) {
        if (!act.pilotId.empty() && inRange(act.assignedNetId)) {
            pilotToNetId[ShopLowerKey(act.pilotId)] = act.assignedNetId;
        }
    }

    return actions;
}

}
