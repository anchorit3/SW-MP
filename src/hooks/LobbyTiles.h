#pragma once

#include "GuiKit.h"

#include "../game/FleetEditor.h"

#include <array>
#include <cstddef>
#include <string>

namespace swmp::lobby {

constexpr uint32_t kColorStd      = 0xFFC0F0F0;
constexpr uint32_t kColorTeal     = 0xFF60C0C0;
constexpr uint32_t kColorGreen    = 0xFFB0F0B0;
constexpr uint32_t kColorYellow   = 0xFFFFFF60;
constexpr uint32_t kColorOrange   = 0xFFFFB040;
constexpr uint32_t kColorBlue     = 0xFF60B0FF;
constexpr uint32_t kColorWhite    = 0xFFFFFFFF;
constexpr uint32_t kColorRed      = 0xFFEB1800;
constexpr uint32_t kColorSelected = 0xFF2F6A9F;

std::string LocalizedOr(const std::string& key, const std::string& fallback);
std::string PilotName(const fleet::RowValue& pilot);
std::string HullName(const fleet::RowValue& hull);
std::string ItemName(fleet::Field field, const fleet::RowValue& value);
std::string FieldName(fleet::Field field);
uint32_t FieldColor(fleet::Field field);
std::string PlainText(const std::string& text);
std::string Excerpt(const std::string& text, size_t limit);

void ShowItemPicture(gui::Picture& picture, fleet::Field field, const fleet::RowValue& value);
void ShowUnitPicture(gui::Picture& picture, const PlayerFleetConfig& config, size_t unit);
void ShowPilotPicture(gui::Picture& picture, const PlayerFleetConfig& config, size_t unit);
fleet::RowValue PilotOf(const PlayerFleetConfig& config, size_t unit);
fleet::RowValue HullOf(const PlayerFleetConfig& config, size_t unit);

class ItemTile {
public:
    void Bind(void* tile, gui::ClickHandler handler);
    void ShowItem(fleet::Field field, const fleet::RowValue& value, bool selected, uint32_t priceColor, bool showPrice = true);
    void ShowEmpty(fleet::Field field, bool selected);
    void ShowBlank();
    void SetCount(uint32_t count);
    void Hide();
    void MoveTo(int left, int top);
    void* Widget() const;

private:
    void ShowFrame(fleet::Field field, bool selected);

    void*           tile_ = nullptr;
    void*           frame_ = nullptr;
    int             frameField_ = -1;
    gui::Visibility visibility_;
    gui::Visibility selection_;
    gui::Picture    picture_;
    gui::TextSlot   price_;
    gui::TextSlot   count_;
    gui::Visibility frameVisibility_;
};

class PilotTile {
public:
    void Bind(void* tile, gui::ClickHandler handler);
    void Show(const std::string& pilotXml, const std::string& name, const std::string& footer, bool selected);
    void ShowUnit(const PlayerFleetConfig& config, size_t unit, bool selected);
    void ShowEmpty(bool selected);
    void Hide();

private:
    gui::Visibility visibility_;
    gui::Visibility selection_;
    gui::Picture    picture_;
    gui::TextSlot   name_;
    gui::TextSlot   footer_;
};

class PageTab {
public:
    void Bind(void* parent, const std::string& name, gui::ClickHandler handler);
    void SetCaption(const std::string& caption);
    void SetActive(bool active);

private:
    gui::Button idle_;
    gui::Button active_;
};

class ShipSheetView {
public:
    void Bind(void* window, const std::string& prefix, const std::array<gui::ClickHandler, 9>& handlers);
    void Show(const PlayerFleetConfig& config, size_t unit, fleet::Row target);
    void SetVisible(bool visible);
    void* SlotWidget(size_t place) const;
    static fleet::Row RowAt(const PlayerFleetConfig& config, size_t unit, size_t place);

private:
    struct SlotWidgets {
        ItemTile        tile;
        void*           nameWidget = nullptr;
        void*           kindWidget = nullptr;
        gui::TextSlot   name;
        gui::TextSlot   kind;
    };

    gui::Visibility visibility_;
    gui::TextSlot   title_;
    gui::TextSlot   about_;
    gui::TextSlot   values1_;
    gui::TextSlot   values2_;
    gui::Picture    portrait_;
    gui::Picture    schematic_;
    std::array<SlotWidgets, 9> slots_;
    std::string     layout_;
};

}
