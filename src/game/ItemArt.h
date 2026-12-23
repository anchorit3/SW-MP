#pragma once

#include "FleetEditor.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace swmp::art {

constexpr size_t kMaxSlotPlaces = 9;

struct SlotPlace {
    fleet::Field field;
    int16_t      x;
    int16_t      y;
};

struct ShipSheet {
    const char* hullXml;
    const char* schematic;
    uint8_t     schematicIndex;
    uint16_t    speed;
    uint16_t    agility;
    uint16_t    sensors;
    uint8_t     slotCount;
    SlotPlace   slots[kMaxSlotPlaces];
};

const ShipSheet* FindShipSheet(const std::string& hullXml);
std::string ModuleImage(const std::string& moduleXml);
std::string HullImage(const std::string& skinXml);
std::string BaseImage(const std::string& baseXml);

}
