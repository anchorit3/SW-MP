#include "LobbyTiles.h"

#include "LobbyText.h"

#include "../game/ItemArt.h"

#include <algorithm>

namespace swmp::lobby {

namespace {

constexpr int kSchematicWidth = 512;
constexpr int kSlotTileSize = 82;
constexpr int kSlotLabelGap = 4;
constexpr int kSlotLabelWidth = 160;
constexpr size_t kLongestAbout = 190;

const art::ShipSheet* SheetOf(const PlayerFleetConfig& config, size_t unit) {
    if (unit == fleet::kBaseUnit) return art::FindShipSheet("Mothership");
    return art::FindShipSheet(HullOf(config, unit).xmlName);
}

const char* FrameTexture(fleet::Field field) {
    switch (field) {
    case fleet::Field::Hull:       return "FrameFighter";
    case fleet::Field::Turret:     return "FrameTurret";
    case fleet::Field::BigGun:     return "FrameBigGun";
    case fleet::Field::SmallGun:   return "FrameSmallGun";
    case fleet::Field::Rocket:     return "FrameMissile";
    case fleet::Field::BaseSystem: return "FrameSystemBig";
    default:                       return "FrameSystem";
    }
}

std::string WithoutSkin(std::string xmlName) {
    const size_t skin = xmlName.rfind("_pl0");
    if (skin != std::string::npos) xmlName.erase(skin);
    if (!xmlName.empty() && xmlName.back() == '0') xmlName.pop_back();
    return xmlName;
}

fleet::RowValue SkinOf(const PlayerFleetConfig& config, size_t unit) {
    return fleet::ReadRow(config, unit, {fleet::Field::Skin, 0});
}

}

std::string LocalizedOr(const std::string& key, const std::string& fallback) {
    const std::string text = gui::Localize(key);
    return text.empty() ? fallback : text;
}

std::string PilotName(const fleet::RowValue& pilot) {
    return LocalizedOr("#M_pilot_Name_" + pilot.xmlName, pilot.displayName);
}

std::string HullName(const fleet::RowValue& hull) {
    return LocalizedOr("#M_Name_" + WithoutSkin(hull.xmlName), hull.displayName);
}

std::string ItemName(fleet::Field field, const fleet::RowValue& value) {
    if (field == fleet::Field::Hull) return HullName(value);
    return LocalizedOr("#M_Name_" + value.xmlName, value.displayName);
}

std::string FieldName(fleet::Field field) {
    switch (field) {
    case fleet::Field::Hull:     return Tr(Text::Hull);
    case fleet::Field::Turret:   return Tr(Text::Turret);
    case fleet::Field::BigGun:   return Tr(Text::BigGun);
    case fleet::Field::SmallGun: return Tr(Text::SmallGun);
    case fleet::Field::Rocket:   return Tr(Text::Rocket);
    default:                     return Tr(Text::System);
    }
}

uint32_t FieldColor(fleet::Field field) {
    switch (fleet::CategoryOf(field)) {
    case fleet::Category::Guns:    return field == fleet::Field::SmallGun ? kColorYellow : kColorOrange;
    case fleet::Category::Rockets: return kColorGreen;
    case fleet::Category::Systems: return kColorBlue;
    default:                       return kColorWhite;
    }
}

std::string PlainText(const std::string& text) {
    std::string plain = text;
    std::replace(plain.begin(), plain.end(), '|', '/');
    return plain;
}

std::string Excerpt(const std::string& text, size_t limit) {
    if (text.size() <= limit) return text;
    const size_t sentence = text.rfind(". ", limit - 1);
    if (sentence != std::string::npos && sentence > limit / 2) return text.substr(0, sentence + 1);
    const size_t word = text.rfind(' ', limit - 3);
    return text.substr(0, word == std::string::npos ? 0 : word) + "...";
}

fleet::RowValue PilotOf(const PlayerFleetConfig& config, size_t unit) {
    return fleet::ReadRow(config, unit, {unit == fleet::kBaseUnit ? fleet::Field::Commander : fleet::Field::Pilot, 0});
}

fleet::RowValue HullOf(const PlayerFleetConfig& config, size_t unit) {
    return fleet::ReadRow(config, unit, {unit == fleet::kBaseUnit ? fleet::Field::BaseHull : fleet::Field::Hull, 0});
}

void ShowItemPicture(gui::Picture& picture, fleet::Field field, const fleet::RowValue& value) {
    if (field == fleet::Field::Hull) {
        picture.Show(gui::Art::Ship, art::HullImage(value.xmlName));
    } else {
        picture.Show(gui::Art::Module, art::ModuleImage(value.xmlName));
    }
}

void ShowUnitPicture(gui::Picture& picture, const PlayerFleetConfig& config, size_t unit) {
    if (unit == fleet::kBaseUnit) {
        picture.Show(gui::Art::Ship, art::BaseImage(HullOf(config, unit).xmlName));
    } else if (fleet::IsUnitActive(config, unit)) {
        picture.Show(gui::Art::Ship, art::HullImage(SkinOf(config, unit).xmlName));
    } else {
        picture.Clear();
    }
}

void ShowPilotPicture(gui::Picture& picture, const PlayerFleetConfig& config, size_t unit) {
    if (!fleet::IsUnitActive(config, unit)) {
        picture.Clear();
        return;
    }
    const uint8_t variant = unit == fleet::kBaseUnit ? config.base.pilotVariant : config.pilots[unit - 1].pilotVariant;
    picture.Show(gui::Art::Pilot, ResolvePilotVariantXmlName(PilotOf(config, unit).xmlName.c_str(), variant));
}

void ItemTile::Bind(void* tile, gui::ClickHandler handler) {
    tile_ = tile;
    frame_ = gui::FindWidget(tile, "pTileFrame");
    frameField_ = -1;
    void* selection = gui::FindWidget(tile, "pTileSel");
    gui::SetPanelColor(selection, kColorSelected);
    visibility_.Bind(tile);
    selection_.Bind(selection);
    picture_.Bind(gui::FindWidget(tile, "pTileImage"));
    price_.Bind(gui::FindWidget(tile, "pTilePrice"));
    count_.Bind(gui::FindWidget(tile, "pTileCount"));
    count_.Set("");
    frameVisibility_.Bind(frame_);
    gui::SetClickHandler(gui::FindWidget(tile, "pTileButton"), handler);
}

void ItemTile::ShowFrame(fleet::Field field, bool selected) {
    visibility_.Set(true);
    selection_.Set(selected);
    frameVisibility_.Set(true);
    if (frameField_ == static_cast<int>(field)) return;
    frameField_ = static_cast<int>(field);
    gui::SetFrame(frame_, FrameTexture(field));
    gui::SetPanelColor(frame_, field == fleet::Field::BaseSystem ? kColorWhite : FieldColor(field));
}

void ItemTile::ShowItem(fleet::Field field, const fleet::RowValue& value, bool selected, uint32_t priceColor, bool showPrice) {
    ShowFrame(field, selected);
    ShowItemPicture(picture_, field, value);
    price_.Set(showPrice ? std::to_string(value.cost) : "", priceColor);
}

void ItemTile::ShowEmpty(fleet::Field field, bool selected) {
    ShowFrame(field, selected);
    picture_.Clear();
    price_.Set("");
}

void ItemTile::ShowBlank() {
    visibility_.Set(true);
    selection_.Set(false);
    frameVisibility_.Set(false);
    picture_.Clear();
    price_.Set("");
    count_.Set("");
}

void ItemTile::SetCount(uint32_t count) {
    count_.Set(count > 1 ? std::to_string(count) : "");
}

void ItemTile::Hide() {
    visibility_.Set(false);
}

void ItemTile::MoveTo(int left, int top) {
    gui::SetPosition(tile_, left, top);
}

void* ItemTile::Widget() const {
    return tile_;
}

namespace {

std::string ShortName(const std::string& name) {
    constexpr size_t kLongestName = 11;
    size_t letters = 0;
    size_t cut = 0;
    for (size_t i = 0; i < name.size(); ++i) {
        if ((static_cast<unsigned char>(name[i]) & 0xC0) == 0x80) continue;
        if (letters++ == kLongestName - 1) cut = i;
    }
    if (letters <= kLongestName) return name;
    const size_t end = name.find_last_not_of(' ', cut - 1);
    return name.substr(0, end + 1) + ".";
}

}

void PilotTile::Bind(void* tile, gui::ClickHandler handler) {
    void* selection = gui::FindWidget(tile, "pPilotSel");
    gui::SetPanelColor(selection, kColorSelected);
    visibility_.Bind(tile);
    selection_.Bind(selection);
    picture_.Bind(gui::FindWidget(tile, "pPilotImage"));
    name_.Bind(gui::FindWidget(tile, "pPilotName"));
    footer_.Bind(gui::FindWidget(tile, "pPilotCost"));
    void* button = gui::FindWidget(tile, "pPilotButton");
    if (handler) {
        gui::SetClickHandler(button, handler);
    } else {
        gui::SetVisible(button, false);
    }
}

void PilotTile::Show(const std::string& pilotXml, const std::string& name, const std::string& footer, bool selected) {
    visibility_.Set(true);
    selection_.Set(selected);
    picture_.Show(gui::Art::Pilot, pilotXml);
    name_.Set(ShortName(name));
    footer_.Set(footer);
}

void PilotTile::ShowUnit(const PlayerFleetConfig& config, size_t unit, bool selected) {
    if (!fleet::IsUnitActive(config, unit)) {
        ShowEmpty(selected);
        return;
    }
    const fleet::RowValue pilot = PilotOf(config, unit);
    const uint8_t variant = unit == fleet::kBaseUnit ? config.base.pilotVariant : config.pilots[unit - 1].pilotVariant;
    Show(ResolvePilotVariantXmlName(pilot.xmlName.c_str(), variant), PilotName(pilot),
         std::to_string(fleet::UnitCost(config, unit)), selected);
}

void PilotTile::ShowEmpty(bool selected) {
    visibility_.Set(true);
    selection_.Set(selected);
    picture_.Clear();
    name_.Set("");
    footer_.Set("");
}

void PilotTile::Hide() {
    visibility_.Set(false);
}

void PageTab::Bind(void* parent, const std::string& name, gui::ClickHandler handler) {
    idle_.Bind(gui::FindWidget(parent, name.c_str()), handler);
    active_.Bind(gui::FindWidget(parent, (name + "On").c_str()), nullptr);
}

void PageTab::SetCaption(const std::string& caption) {
    idle_.SetCaption(caption);
    active_.SetCaption(caption);
}

void PageTab::SetActive(bool active) {
    idle_.SetVisible(!active);
    active_.SetVisible(active);
}

void ShipSheetView::Bind(void* window, const std::string& prefix, const std::array<gui::ClickHandler, 9>& handlers) {
    void* sheet = gui::FindWidget(window, prefix.c_str());
    const auto find = [&](const std::string& name) { return gui::FindWidget(sheet, (prefix + name).c_str()); };
    visibility_.Bind(sheet);
    title_.Bind(find("Title"));
    about_.Bind(find("About"));
    values1_.Bind(find("Values1"));
    values2_.Bind(find("Values2"));
    portrait_.Bind(find("PictureImage"));
    schematic_.Bind(find("Schematic"));
    gui::SetLines(find("Names1"), LocalizedOr("#UI_ShipInfo1Captions", "Shields|Max speed|Agility"));
    gui::SetLines(find("Names2"), LocalizedOr("#UI_ShipInfo2Captions", "Armour|Sensor range"));
    for (size_t i = 0; i < slots_.size(); ++i) {
        SlotWidgets& slot = slots_[i];
        const std::string suffix = std::to_string(i);
        slot.tile.Bind(find("Slot" + suffix), handlers[i]);
        slot.nameWidget = find("SlotName" + suffix);
        slot.kindWidget = find("SlotKind" + suffix);
        slot.name.Bind(slot.nameWidget);
        slot.kind.Bind(slot.kindWidget);
    }
    layout_.clear();
}

void ShipSheetView::SetVisible(bool visible) {
    visibility_.Set(visible);
}

void* ShipSheetView::SlotWidget(size_t place) const {
    return slots_[place].tile.Widget();
}

fleet::Row ShipSheetView::RowAt(const PlayerFleetConfig& config, size_t unit, size_t place) {
    const art::ShipSheet* sheet = SheetOf(config, unit);
    if (!sheet || place >= sheet->slotCount) return {fleet::Field::Hull, fleet::kNoSlot};
    const fleet::Field field = sheet->slots[place].field;
    const size_t slot = std::count_if(sheet->slots, sheet->slots + place,
                                      [field](const art::SlotPlace& other) { return other.field == field; });
    return {field, slot};
}

void ShipSheetView::Show(const PlayerFleetConfig& config, size_t unit, fleet::Row target) {
    const bool active = fleet::IsUnitActive(config, unit);
    const bool isBase = unit == fleet::kBaseUnit;
    const art::ShipSheet* sheet = active ? SheetOf(config, unit) : nullptr;
    ShowUnitPicture(portrait_, config, unit);
    if (!sheet) {
        title_.Set(Tr(Text::EmptyHint));
        about_.Set("");
        values1_.Set("");
        values2_.Set("");
        schematic_.Clear();
        for (SlotWidgets& slot : slots_) {
            slot.tile.Hide();
            slot.name.Set("");
            slot.kind.Set("");
        }
        return;
    }

    const HullSpec* hull = isBase ? nullptr : &GetHullSpecSafe(config.pilots[unit - 1].hullIdx);
    const std::string shield = std::to_string(hull ? hull->shield : 200);
    const std::string armour = std::to_string(hull ? hull->hp : 2000);
    title_.Set(isBase ? LocalizedOr("#M_Name_Mothership", Tr(Text::Mothership)) : HullName(HullOf(config, unit)));
    about_.Set(isBase ? "" : Excerpt(gui::Localize("#M_LDesc_" + WithoutSkin(HullOf(config, unit).xmlName)), kLongestAbout));
    values1_.Set(shield + "|" + std::to_string(sheet->speed) + "|" + std::to_string(sheet->agility));
    values2_.Set(armour + "|" + std::to_string(sheet->sensors));
    schematic_.Show(gui::Art::Schematic, sheet->schematic, sheet->schematicIndex);

    const bool moved = layout_ != sheet->hullXml;
    layout_ = sheet->hullXml;
    for (size_t i = 0; i < slots_.size(); ++i) {
        SlotWidgets& slot = slots_[i];
        if (i >= sheet->slotCount) {
            slot.tile.Hide();
            slot.name.Set("");
            slot.kind.Set("");
            continue;
        }
        const art::SlotPlace& place = sheet->slots[i];
        const bool rightSide = place.x + kSlotTileSize > kSchematicWidth - 60;
        const bool labelAbove = isBase && place.y > 200;
        if (moved) {
            const int labelLeft = labelAbove ? place.x
                                  : rightSide ? place.x - kSlotLabelGap - kSlotLabelWidth / 2
                                              : place.x + kSlotTileSize + kSlotLabelGap;
            const int labelTop = labelAbove ? place.y - 42 : place.y + 40;
            slot.tile.MoveTo(place.x, place.y);
            gui::SetPosition(slot.nameWidget, labelLeft, labelTop);
            gui::SetPosition(slot.kindWidget, labelLeft, labelTop + 20);
        }
        const fleet::Row row = RowAt(config, unit, i);
        const fleet::RowValue value = fleet::ReadRow(config, unit, row);
        const bool selected = row.field == target.field && row.slot == target.slot;
        if (value.index == 0) {
            slot.tile.ShowEmpty(row.field, selected);
            slot.name.Set("");
        } else {
            slot.tile.ShowItem(row.field, value, selected, kColorStd, false);
            slot.name.Set(ItemName(row.field, value), FieldColor(row.field));
        }
        slot.kind.Set(FieldName(row.field), FieldColor(row.field));
    }
}

}
