#pragma once

#include "CoopCampaignSave.h"

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

enum class ShopTier : uint8_t {
    Standard = 0,
    BlackMarket = 1,
};

enum class PortModuleCategory : uint8_t {
    Unknown = 0,
    BigGun = 1,
    SmallGun = 2,
    Rocket = 3,
    FighterSystem = 4,
    BaseTurret = 5,
    BaseSystem = 6,
};

PortModuleCategory ClassifyPortModule(const std::string& xmlName);

struct PortShopItem {
    std::string xmlName;
    std::string displayName;
    bool isShip = false;
    int32_t buyPrice = 0;
    int32_t sellPrice = 0;
    ShopTier tier = ShopTier::Standard;
};

const std::vector<PortShopItem>& GetPortShopCatalog();

const PortShopItem* FindPortShopItem(const std::string& xmlName, bool isShip);

std::vector<PortShopItem> GetAvailableShopItems(const CoopCampaignSave& save,
                                                uint8_t viewerPlayer,
                                                ShopTier tier);

bool BuyPortShopItem(CoopCampaignSave& save,
                     uint8_t buyerPlayer,
                     const std::string& xmlName,
                     bool isShip,
                     int32_t count = 1);

bool BuyBlackMarketItem(CoopCampaignSave& save,
                        uint8_t buyerPlayer,
                        uint8_t recipientPlayer,
                        const std::string& xmlName,
                        bool isShip,
                        int32_t count = 1);

bool SellPortItem(CoopCampaignSave& save,
                  uint8_t playerIndex,
                  const std::string& xmlName,
                  bool isShip,
                  int32_t count = 1,
                  bool fromPortStorage = true);

bool MoveItemPortToCargo(CoopCampaignSave& save,
                         uint8_t playerIndex,
                         const std::string& xmlName,
                         bool isShip,
                         int32_t count = 1);

bool MoveItemCargoToPort(CoopCampaignSave& save,
                         uint8_t playerIndex,
                         const std::string& xmlName,
                         bool isShip,
                         int32_t count = 1);

bool MountCampaignPilotModule(CoopCampaignSave& save,
                              uint8_t playerIndex,
                              const std::string& pilotId,
                              const std::string& moduleXml);

bool UnmountCampaignPilotModule(CoopCampaignSave& save,
                                uint8_t playerIndex,
                                const std::string& pilotId,
                                const std::string& moduleXml);

bool MountCampaignMothershipModule(CoopCampaignSave& save,
                                   uint8_t playerIndex,
                                   const std::string& moduleXml);

bool UnmountCampaignMothershipModule(CoopCampaignSave& save,
                                     uint8_t playerIndex,
                                     const std::string& moduleXml);

} // namespace swmp
