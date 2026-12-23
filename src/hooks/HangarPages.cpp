#include "DragTracker.h"
#include "LobbyModel.h"
#include "LobbyPages.h"
#include "LobbyText.h"
#include "LobbyTiles.h"

#include "../game/ItemArt.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <utility>

namespace swmp::lobby {

namespace {

constexpr size_t kShopTiles = 15;
constexpr size_t kStockTiles = 8;
constexpr size_t kRosterTiles = 18;
constexpr size_t kFilters = 5;
constexpr size_t kSheetSlots = 9;
constexpr size_t kNothing = static_cast<size_t>(-1);
constexpr uint32_t kNoticeMs = 2500;
constexpr size_t kLongestStory = 215;
constexpr size_t kLongestDescription = 270;

struct HangarTile {
    void*           widget = nullptr;
    gui::Visibility selection;
    gui::Picture    ship;
    gui::Picture    pilot;
};

struct TeamView {
    std::array<PilotTile, fleet::kUnitCount> units;
    std::array<PilotTile, kRosterTiles>      roster;
    gui::TextSlot   commander;
    gui::TextSlot   about;
    gui::TextSlot   paint;
    gui::TextSlot   rosterTitle;
    PageTab         pilotsTab;
    PageTab         shipTab;
    ShipSheetView   sheet;
    gui::Visibility rosterPanel;
    gui::Button     look;
    gui::Button     toggle;
    gui::Visibility skinLeft;
    gui::Visibility skinRight;
};

struct BaseView {
    void*           page = nullptr;
    void*           mothershipWidget = nullptr;
    void*           sheetWidget = nullptr;
    void*           strip = nullptr;
    ItemTile        dragged;
    gui::TextSlot   notice;
    gui::Visibility mothershipSelection;
    gui::Picture    mothership;
    std::array<gui::Picture, kMaxPilotSlots> miniPilots;
    std::array<HangarTile, kMaxPilotSlots>   hangars;
    gui::TextSlot   account;
    PageTab         shopTab;
    PageTab         shipTab;
    ShipSheetView   sheet;
    gui::Visibility sheetFrame;
    gui::Visibility shopFrame;
    gui::Visibility shopPanel;
    std::array<ItemTile, kShopTiles> shop;
    std::array<ItemTile, kStockTiles> stock;
    std::array<PageTab, kFilters>    filters;
    gui::Button     shopLeft;
    gui::Button     shopRight;
    gui::Button     stockLeft;
    gui::Button     stockRight;
    ItemTile        infoTile;
    gui::TextSlot   infoTitle;
    gui::TextSlot   infoText;
    gui::TextSlot   infoNames;
    gui::TextSlot   infoValues;
    gui::TextSlot   infoSlots;
    gui::Button     buy;
    gui::Button     sell;
};

TeamView        g_team;
BaseView        g_base;
size_t          g_unit = 1;
bool            g_teamShowsShip = false;
bool            g_baseShowsShip = true;
fleet::Category g_category = fleet::Category::All;
size_t          g_shopPage = 0;
size_t          g_stockPage = 0;

enum class Picked { Nothing, Offer, Stored, Mounted };

struct Selection {
    Picked       kind = Picked::Nothing;
    fleet::Field field = fleet::Field::Hull;
    size_t       index = 0;
    size_t       slot = fleet::kNoSlot;

    bool IsItem(Picked wanted, fleet::Field itemField, size_t itemIndex) const {
        return kind == wanted && field == itemField && index == itemIndex;
    }
};

Selection   g_selection;
uint32_t    g_selectedAt = 0;
uint32_t    g_noticeUntil = 0;
DragTracker g_drag;
Selection   g_dragged;
gui::Point  g_dragStart;

template <typename Edit>
void EditHoldings(Edit edit) {
    fleet::Holdings holdings = CurrentHoldings();
    edit(holdings);
    ApplyHoldings(holdings);
}

bool SelectOrDetectDoubleClick(const Selection& picked) {
    const bool again = g_selection.IsItem(picked.kind, picked.field, picked.index) && g_selection.slot == picked.slot;
    const bool isDouble = again && GetTickCount() - g_selectedAt <= GetDoubleClickTime();
    g_selection = again ? Selection{} : picked;
    g_selectedAt = GetTickCount();
    return isDouble;
}

void ClearSelection() {
    g_selection = Selection{};
}

fleet::Row MountedTarget() {
    return {g_selection.field, g_selection.kind == Picked::Mounted ? g_selection.slot : fleet::kNoSlot};
}

void SelectUnit(size_t unit) {
    g_unit = unit;
    if (g_selection.kind == Picked::Mounted) ClearSelection();
}

void SelectCategory(fleet::Category category) {
    g_category = category;
    g_shopPage = 0;
    g_stockPage = 0;
}

fleet::Stock VisibleStock() {
    fleet::Stock stock = CurrentHoldings().stock;
    stock.erase(std::remove_if(stock.begin(), stock.end(), [](const fleet::StockItem& item) {
                    return g_category != fleet::Category::All && g_category != fleet::CategoryOf(item.field);
                }), stock.end());
    return stock;
}

void SelectSlot(const PlayerFleetConfig& config, fleet::Row row) {
    const size_t mounted = fleet::ReadRow(config, g_unit, row).index;
    if (mounted == 0) {
        ClearSelection();
        SelectCategory(fleet::CategoryOf(row.field));
        return;
    }
    if (!SelectOrDetectDoubleClick({Picked::Mounted, row.field, mounted, row.slot})) return;
    EditHoldings([&](fleet::Holdings& holdings) { fleet::Unmount(holdings, g_unit, row); });
}

void ShowUnitSheet(size_t unit) {
    g_unit = unit;
    g_baseShowsShip = true;
    ClearSelection();
}

void FitStored(size_t unit, const Selection& item) {
    fleet::Holdings holdings = CurrentHoldings();
    if (fleet::FitFromStock(holdings, unit, item.field, item.index)) {
        ApplyHoldings(holdings);
    } else {
        g_noticeUntil = GetTickCount() + kNoticeMs;
    }
    ShowUnitSheet(unit);
}

void MoveMounted(size_t unit, const Selection& item, fleet::Row target) {
    fleet::Holdings holdings = CurrentHoldings();
    if (fleet::SwapSlots(holdings.fleet, g_unit, {item.field, item.slot}, unit, target)) {
        ApplyHoldings(holdings);
    } else {
        g_noticeUntil = GetTickCount() + kNoticeMs;
    }
    ShowUnitSheet(unit);
}

template <size_t Unit>
void __cdecl OnUnit(void*) {
    SelectUnit(Unit);
}

template <size_t Unit>
void __cdecl OnHangar(void*) {
    if (g_drag.BlocksClicks()) return;
    const Selection carried = g_selection;
    SelectUnit(Unit);
    g_baseShowsShip = true;
    if (carried.kind == Picked::Offer) ClearSelection();
    if (Unit == fleet::kBaseUnit || carried.kind != Picked::Stored || carried.field != fleet::Field::Hull) return;
    EditHoldings([&](fleet::Holdings& holdings) { fleet::PlaceHullFromStock(holdings, Unit, carried.index); });
    ClearSelection();
}

template <size_t Index>
void __cdecl OnRoster(void*) {
    EditHoldings([](fleet::Holdings& holdings) { fleet::HirePilot(holdings, g_unit, Index); });
}

template <size_t Place>
void __cdecl OnBaseSlot(void*) {
    if (g_drag.BlocksClicks()) return;
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const fleet::Row row = ShipSheetView::RowAt(config, g_unit, Place);
    if (row.slot == fleet::kNoSlot) return;
    if (g_selection.kind != Picked::Stored || g_selection.field != row.field) {
        SelectSlot(config, row);
        return;
    }
    EditHoldings([&](fleet::Holdings& holdings) { fleet::MountFromStock(holdings, g_unit, row, g_selection.index); });
    ClearSelection();
}

template <size_t Place>
void __cdecl OnTeamSlot(void*) {
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const fleet::Row row = ShipSheetView::RowAt(config, g_unit, Place);
    if (row.slot == fleet::kNoSlot) return;
    ClearSelection();
    SelectSlot(config, row);
    SelectCategory(fleet::CategoryOf(row.field));
    g_baseShowsShip = true;
    OpenPage(Page::Base);
}

template <size_t Index>
void __cdecl OnShopItem(void*) {
    const auto items = fleet::ShopItems(g_category);
    const size_t index = g_shopPage * kShopTiles + Index;
    if (index < items.size()) g_selection = {Picked::Offer, items[index].field, items[index].value.index};
}

template <size_t Index>
void __cdecl OnStock(void*) {
    if (g_drag.BlocksClicks()) return;
    if (g_selection.kind == Picked::Mounted) {
        EditHoldings([](fleet::Holdings& holdings) { fleet::Unmount(holdings, g_unit, MountedTarget()); });
        ClearSelection();
        return;
    }
    const fleet::Stock stock = VisibleStock();
    const size_t index = g_stockPage * kStockTiles + Index;
    if (index >= stock.size()) {
        ClearSelection();
        return;
    }
    const fleet::StockItem& item = stock[index];
    const Selection picked{Picked::Stored, item.field, item.index};
    if (SelectOrDetectDoubleClick(picked)) FitStored(g_unit, picked);
}

template <size_t Index>
void __cdecl OnFilter(void*) {
    SelectCategory(static_cast<fleet::Category>(Index));
    if (g_selection.kind != Picked::Mounted) ClearSelection();
}

template <int Step>
void __cdecl OnSkin(void*) {
    EditHoldings([](fleet::Holdings& holdings) {
        if (g_unit != fleet::kBaseUnit) fleet::StepRow(holdings.fleet, g_unit, {fleet::Field::Skin, 0}, Step);
    });
}

template <int Step>
void __cdecl OnSquadPaint(void*) {
    EditHoldings([](fleet::Holdings& holdings) { fleet::StepSquadPaint(holdings.fleet, Step); });
}

template <int Step>
void __cdecl OnBaseSkin(void*) {
    SelectUnit(fleet::kBaseUnit);
    EditHoldings([](fleet::Holdings& holdings) { fleet::StepRow(holdings.fleet, fleet::kBaseUnit, {fleet::Field::BaseHull, 0}, Step); });
}

template <int Step>
void __cdecl OnShopPage(void*) {
    g_shopPage += Step;
}

template <int Step>
void __cdecl OnStockPage(void*) {
    g_stockPage += Step;
}

template <bool ShowShip>
void __cdecl OnTeamTab(void*) {
    g_teamShowsShip = ShowShip;
}

template <bool ShowShip>
void __cdecl OnBaseTab(void*) {
    g_baseShowsShip = ShowShip;
    ClearSelection();
}

void __cdecl OnLook(void*) {
    EditHoldings([](fleet::Holdings& holdings) { fleet::StepRow(holdings.fleet, g_unit, {fleet::Field::PilotVariant, 0}, 1); });
}

void __cdecl OnToggleUnit(void*) {
    EditHoldings([](fleet::Holdings& holdings) { fleet::ToggleUnit(holdings, g_unit); });
    ClearSelection();
}

void __cdecl OnAutoEquip(void*) {
    const uint32_t budget = MpSession::GetSnapshot().budgetCredits;
    EditHoldings([budget](fleet::Holdings& holdings) { fleet::AutoEquipUnit(holdings, g_unit, budget); });
    ClearSelection();
}

void __cdecl OnStrip(void*) {
    EditHoldings([](fleet::Holdings& holdings) { fleet::StripUnit(holdings, g_unit); });
    ClearSelection();
}

void __cdecl OnStarter(void*) {
    ResetToStarterFleet();
    ClearSelection();
}

bool CanAfford(const fleet::RowValue& item, uint32_t budget) {
    return SpentCredits() + item.cost <= budget;
}

void __cdecl OnBuy(void*) {
    if (g_selection.kind != Picked::Offer) return;
    if (!CanAfford(fleet::DescribeItem(g_selection.field, g_selection.index), MpSession::GetSnapshot().budgetCredits)) return;
    EditHoldings([](fleet::Holdings& holdings) { fleet::AddToStock(holdings.stock, g_selection.field, g_selection.index); });
}

void __cdecl OnSell(void*) {
    if (g_selection.kind != Picked::Stored) return;
    EditHoldings([](fleet::Holdings& holdings) { fleet::SellFromStock(holdings, g_selection.field, g_selection.index); });
    if (fleet::CountInStock(CurrentHoldings().stock, g_selection.field, g_selection.index) == 0) ClearSelection();
}

template <size_t... I>
std::array<gui::ClickHandler, sizeof...(I)> TeamSlotHandlers(std::index_sequence<I...>) {
    return {&OnTeamSlot<I>...};
}

template <size_t... I>
std::array<gui::ClickHandler, sizeof...(I)> BaseSlotHandlers(std::index_sequence<I...>) {
    return {&OnBaseSlot<I>...};
}

template <size_t... I>
void BindUnits(void* page, std::index_sequence<I...>) {
    (g_team.units[I + 1].Bind(gui::FindWidget(page, ("pTeamPilot" + std::to_string(I)).c_str()), &OnUnit<I + 1>), ...);
}

template <size_t... I>
void BindRoster(void* page, std::index_sequence<I...>) {
    (g_team.roster[I].Bind(gui::FindWidget(page, ("pRosterPilot" + std::to_string(I)).c_str()), &OnRoster<I>), ...);
}

template <size_t Index>
void BindHangar(void* page) {
    const std::string suffix = std::to_string(Index);
    void* tile = gui::FindWidget(page, ("pHangar" + suffix).c_str());
    g_base.hangars[Index].widget = tile;
    void* selection = gui::FindWidget(tile, "pHangarSel");
    gui::SetPanelColor(selection, kColorSelected);
    g_base.hangars[Index].selection.Bind(selection);
    g_base.hangars[Index].ship.Bind(gui::FindWidget(tile, "pHangarShip"));
    g_base.hangars[Index].pilot.Bind(gui::FindWidget(tile, "pHangarPilot"));
    gui::SetText(gui::FindWidget(tile, "pHangarNumber"), std::to_string(Index + 1));
    gui::SetClickHandler(gui::FindWidget(tile, "pHangarButton"), &OnHangar<Index + 1>);
    void* mini = gui::FindWidget(page, ("pMini" + suffix).c_str());
    g_base.miniPilots[Index].Bind(gui::FindWidget(mini, "pMiniImage"));
}

template <size_t... I>
void BindHangars(void* page, std::index_sequence<I...>) {
    (BindHangar<I>(page), ...);
}

template <size_t... I>
void BindShop(void* page, std::index_sequence<I...>) {
    (g_base.shop[I].Bind(gui::FindWidget(page, ("pShopItem" + std::to_string(I)).c_str()), &OnShopItem<I>), ...);
}

template <size_t... I>
void BindStock(void* page, std::index_sequence<I...>) {
    (g_base.stock[I].Bind(gui::FindWidget(page, ("pGear" + std::to_string(I)).c_str()), &OnStock<I>), ...);
}

template <size_t... I>
void BindFilters(void* page, std::index_sequence<I...>) {
    (g_base.filters[I].Bind(page, "pFilter" + std::to_string(I), &OnFilter<I>), ...);
}

void* HangarWidget(size_t unit) {
    return unit == fleet::kBaseUnit ? g_base.mothershipWidget : g_base.hangars[unit - 1].widget;
}

size_t SlotUnderCursor() {
    if (!g_baseShowsShip) return kNothing;
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    for (size_t place = 0; fleet::IsUnitActive(config, g_unit) && place < kSheetSlots; ++place) {
        if (ShipSheetView::RowAt(config, g_unit, place).slot == fleet::kNoSlot) continue;
        if (gui::Contains(g_base.sheet.SlotWidget(place), g_drag.Cursor())) return place;
    }
    return kNothing;
}

void PickUp() {
    g_dragged = Selection{};
    const size_t place = SlotUnderCursor();
    if (place != kNothing) {
        const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
        const fleet::Row row = ShipSheetView::RowAt(config, g_unit, place);
        const size_t mounted = fleet::ReadRow(config, g_unit, row).index;
        if (mounted == 0) return;
        g_dragged = {Picked::Mounted, row.field, mounted, row.slot};
        g_dragStart = gui::PositionWithin(g_base.sheet.SlotWidget(place), g_base.page);
        return;
    }
    const fleet::Stock stock = VisibleStock();
    for (size_t i = 0; i < kStockTiles; ++i) {
        const size_t index = g_stockPage * kStockTiles + i;
        if (index >= stock.size()) return;
        if (!gui::Contains(g_base.stock[i].Widget(), g_drag.Cursor())) continue;
        g_dragged = {Picked::Stored, stock[index].field, stock[index].index};
        g_dragStart = gui::PositionWithin(g_base.stock[i].Widget(), g_base.page);
        return;
    }
}

void DropOnUnit(size_t unit, const Selection& item) {
    if (item.kind == Picked::Stored) {
        FitStored(unit, item);
    } else if (unit != g_unit) {
        const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
        MoveMounted(unit, item, {item.field, fleet::SuitableSlot(config, unit, item.field)});
    }
}

void DropOnSlot(size_t place, const Selection& item) {
    const fleet::Row row = ShipSheetView::RowAt(MpSession::GetLocalFleetConfig(), g_unit, place);
    if (item.kind == Picked::Mounted) {
        MoveMounted(g_unit, item, row);
    } else if (item.field == row.field) {
        EditHoldings([&](fleet::Holdings& holdings) { fleet::MountFromStock(holdings, g_unit, row, item.index); });
    } else {
        FitStored(g_unit, item);
    }
}

void Drop() {
    const Selection item = std::exchange(g_dragged, Selection{});
    ClearSelection();
    const gui::Point cursor = g_drag.Cursor();
    if (gui::Contains(g_base.strip, cursor)) {
        if (item.kind == Picked::Mounted) {
            EditHoldings([&](fleet::Holdings& holdings) { fleet::Unmount(holdings, g_unit, {item.field, item.slot}); });
        }
        return;
    }
    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) {
        if (gui::Contains(HangarWidget(unit), cursor)) {
            DropOnUnit(unit, item);
            return;
        }
    }
    const size_t place = SlotUnderCursor();
    if (place != kNothing) {
        DropOnSlot(place, item);
    } else if (g_baseShowsShip && gui::Contains(g_base.sheetWidget, cursor)) {
        DropOnUnit(g_unit, item);
    }
}

void UpdateDrag() {
    const DragTracker::Step step = g_drag.Poll();
    if (step == DragTracker::Step::Pressed) PickUp();
    if (step == DragTracker::Step::Started) g_selection = g_dragged;
    if (step == DragTracker::Step::Dropped && g_dragged.kind != Picked::Nothing) Drop();
    const bool carrying = step == DragTracker::Step::Started || step == DragTracker::Step::Moving;
    if (!carrying || g_dragged.kind == Picked::Nothing) {
        g_base.dragged.Hide();
        return;
    }
    const gui::Point offset = g_drag.Offset();
    g_base.dragged.MoveTo(g_dragStart.x + offset.x, g_dragStart.y + offset.y);
    g_base.dragged.ShowItem(g_dragged.field, fleet::DescribeItem(g_dragged.field, g_dragged.index), false, kColorStd, false);
}

std::string AboutPilot(const PlayerFleetConfig& config) {
    if (!fleet::IsUnitActive(config, g_unit)) return Tr(Text::EmptyHint);
    const std::string pilot = PilotOf(config, g_unit).xmlName;
    const std::string story = gui::Localize("#M_pilot_Back_" + pilot);
    const std::string role = PilotRole(g_unit == fleet::kBaseUnit ? GetBasePilotSpecSafe(config.base.pilotIdx).role
                                                                  : GetFighterPilotSpecSafe(config.pilots[g_unit - 1].pilotIdx).role);
    return story.empty() ? role : role + "|" + Excerpt(story, kLongestStory);
}

const char* PilotXmlForLook(const PlayerFleetConfig& config) {
    return g_unit == fleet::kBaseUnit ? GetBasePilotSpecSafe(config.base.pilotIdx).xmlName
                                      : GetFighterPilotSpecSafe(config.pilots[g_unit - 1].pilotIdx).xmlName;
}

void ShowItemDetails(const fleet::ShopItem& item) {
    g_base.infoTitle.Set(ItemName(item.field, item.value));
    if (item.field != fleet::Field::Hull) {
        std::string description = gui::Localize("#M_LDesc_" + item.value.xmlName);
        if (description.empty()) description = gui::Localize("#M_SDesc_" + item.value.xmlName);
        g_base.infoText.Set(description.empty() ? FieldName(item.field) : Excerpt(description, kLongestDescription));
        g_base.infoNames.Set("");
        g_base.infoValues.Set("");
        g_base.infoSlots.Set("");
        return;
    }
    const HullSpec& hull = GetHullSpecSafe(static_cast<uint8_t>(item.value.index));
    const art::ShipSheet* sheet = art::FindShipSheet(hull.xmlName);
    g_base.infoText.Set("");
    g_base.infoNames.Set(Tr(Text::HullStats));
    g_base.infoValues.Set(std::to_string(hull.shield) + "|" + std::to_string(hull.hp) + "|" + std::to_string(sheet ? sheet->speed : 0) +
                          "|" + std::to_string(sheet ? sheet->agility : 0));
    const auto count = [](Text name, unsigned slots) { return std::string(Tr(name)) + ": " + std::to_string(slots) + "|"; };
    g_base.infoSlots.Set(count(Text::BigGuns, hull.bigGuns) + count(Text::SmallGuns, hull.smallGuns) +
                         count(Text::Rockets, hull.rockets) + count(Text::Systems, hull.systems));
}

fleet::RowValue PricedForSale(fleet::Field field, size_t index) {
    fleet::RowValue item = fleet::DescribeItem(field, index);
    item.cost = fleet::SalePrice(item.cost);
    return item;
}

void ShowInfo(uint32_t budget) {
    const bool offered = g_selection.kind == Picked::Offer;
    const bool stored = g_selection.kind == Picked::Stored;
    g_base.buy.SetVisible(offered);
    g_base.sell.SetVisible(stored);
    if (!offered && !stored) {
        g_base.infoTile.Hide();
        g_base.infoTitle.Set("");
        g_base.infoText.Set(Tr(Text::ShopHint));
        g_base.infoNames.Set("");
        g_base.infoValues.Set("");
        g_base.infoSlots.Set("");
        return;
    }
    const fleet::ShopItem item{g_selection.field, fleet::DescribeItem(g_selection.field, g_selection.index)};
    g_base.infoTile.ShowItem(item.field, stored ? PricedForSale(item.field, item.value.index) : item.value, false, kColorStd);
    g_base.buy.SetEnabled(CanAfford(item.value, budget));
    ShowItemDetails(item);
}

size_t ClampPage(size_t& page, size_t items, size_t tiles, gui::Button& left, gui::Button& right) {
    const size_t pages = (std::max<size_t>)(1, (items + tiles - 1) / tiles);
    page = (std::min)(page, pages - 1);
    left.SetEnabled(page > 0);
    right.SetEnabled(page + 1 < pages);
    return page * tiles;
}

void ShowShop(uint32_t budget) {
    const auto items = fleet::ShopItems(g_category);
    const size_t first = ClampPage(g_shopPage, items.size(), kShopTiles, g_base.shopLeft, g_base.shopRight);
    for (size_t i = 0; i < kShopTiles; ++i) {
        if (first + i >= items.size()) {
            g_base.shop[i].ShowBlank();
            continue;
        }
        const fleet::ShopItem& item = items[first + i];
        g_base.shop[i].ShowItem(item.field, item.value, g_selection.IsItem(Picked::Offer, item.field, item.value.index),
                                CanAfford(item.value, budget) ? kColorStd : kColorRed);
    }
}

void ShowStock() {
    const fleet::Stock stock = VisibleStock();
    const size_t first = ClampPage(g_stockPage, stock.size(), kStockTiles, g_base.stockLeft, g_base.stockRight);
    for (size_t i = 0; i < kStockTiles; ++i) {
        if (first + i >= stock.size()) {
            g_base.stock[i].ShowBlank();
            continue;
        }
        const fleet::StockItem& item = stock[first + i];
        g_base.stock[i].ShowItem(item.field, PricedForSale(item.field, item.index),
                                 g_selection.IsItem(Picked::Stored, item.field, item.index), kColorStd, !g_baseShowsShip);
        g_base.stock[i].SetCount(item.count);
    }
}

}

void BindTeamPage(void* window) {
    void* page = gui::FindWidget(window, "pPageTeam");
    g_team = TeamView{};
    BindUnits(page, std::make_index_sequence<kMaxPilotSlots>());
    g_team.units[fleet::kBaseUnit].Bind(gui::FindWidget(page, "pTeamPilot6"), &OnUnit<fleet::kBaseUnit>);
    BindRoster(page, std::make_index_sequence<kRosterTiles>());
    g_team.commander.Bind(gui::FindWidget(page, "pCommanderText"));
    g_team.about.Bind(gui::FindWidget(page, "pAboutText"));
    g_team.paint.Bind(gui::FindWidget(page, "pPaintName"));
    gui::SetClickHandler(gui::FindWidget(page, "pPaintLeft"), &OnSquadPaint<-1>);
    gui::SetClickHandler(gui::FindWidget(page, "pPaintRight"), &OnSquadPaint<1>);
    gui::SetText(gui::FindWidget(page, "pPaintTitle"), Tr(Text::SquadPaint));
    g_team.rosterTitle.Bind(gui::FindWidget(page, "pRosterTitle"));
    g_team.pilotsTab.Bind(page, "pTabPilots", &OnTeamTab<false>);
    g_team.shipTab.Bind(page, "pTabTeamShip", &OnTeamTab<true>);
    g_team.sheet.Bind(page, "pTeamSheet", TeamSlotHandlers(std::make_index_sequence<kSheetSlots>()));
    g_team.rosterPanel.Bind(gui::FindWidget(page, "pRoster"));
    g_team.look.Bind(gui::FindWidget(page, "pLook"), &OnLook);
    g_team.toggle.Bind(gui::FindWidget(page, "pToggleUnit"), &OnToggleUnit);
    void* skinLeft = gui::FindWidget(page, "pTeamSheetSkinLeft");
    void* skinRight = gui::FindWidget(page, "pTeamSheetSkinRight");
    gui::SetClickHandler(skinLeft, &OnSkin<-1>);
    gui::SetClickHandler(skinRight, &OnSkin<1>);
    g_team.skinLeft.Bind(skinLeft);
    g_team.skinRight.Bind(skinRight);

    gui::SetText(gui::ItemLabel(gui::FindWidget(page, "pTeamCaption")), Tr(Text::Pilot));
    gui::SetText(gui::FindWidget(page, "pAboutHeaderText"), LocalizedOr("#UI_PilotInfoAbout", Tr(Text::Pilot)));
    g_team.pilotsTab.SetCaption(Tr(Text::Pilots));
    g_team.shipTab.SetCaption(LocalizedOr("#UI_ShipInfoCaption", Tr(Text::Hull)));
}

void UpdateTeamPage(const PlayerFleetConfig& config) {
    const bool isBase = g_unit == fleet::kBaseUnit;
    const bool active = fleet::IsUnitActive(config, g_unit);
    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) g_team.units[unit].ShowUnit(config, unit, unit == g_unit);
    g_team.commander.Set(std::string(Tr(Text::Commander)) + "|" + PilotRole(GetBasePilotSpecSafe(config.base.pilotIdx).role));
    g_team.about.Set(AboutPilot(config));
    g_team.paint.Set(PaintName(fleet::SquadPaint(config)));
    g_team.pilotsTab.SetActive(!g_teamShowsShip);
    g_team.shipTab.SetActive(g_teamShowsShip);
    g_team.rosterPanel.Set(!g_teamShowsShip);
    g_team.sheet.SetVisible(g_teamShowsShip);
    if (g_teamShowsShip) {
        g_team.sheet.Show(config, g_unit, {fleet::Field::Hull, fleet::kNoSlot});
        g_team.skinLeft.Set(active && !isBase);
        g_team.skinRight.Set(active && !isBase);
        return;
    }

    g_team.rosterTitle.Set(isBase ? Tr(Text::PickCommander) : std::string(Tr(Text::PickPilot)) + " " + std::to_string(g_unit));
    const auto roster = fleet::PilotRoster(g_unit);
    const size_t current = active ? PilotOf(config, g_unit).index : kNothing;
    for (size_t i = 0; i < kRosterTiles; ++i) {
        if (i < roster.size()) {
            g_team.roster[i].Show(roster[i].xmlName, PilotName(roster[i]), std::to_string(roster[i].cost), i == current);
        } else {
            g_team.roster[i].Hide();
        }
    }
    g_team.look.SetCaption(Tr(Text::Variant));
    g_team.look.SetEnabled(active && PilotHasAltVariant(PilotXmlForLook(config)));
    g_team.toggle.SetCaption(Tr(active && !isBase ? Text::RemovePilot : Text::AddPilot));
    g_team.toggle.SetEnabled(!isBase);
}

void BindBasePage(void* window) {
    void* page = gui::FindWidget(window, "pPageBase");
    g_base = BaseView{};
    g_base.page = page;
    g_base.mothershipWidget = gui::FindWidget(page, "pMothership");
    g_base.sheetWidget = gui::FindWidget(page, "pBaseSheet");
    g_base.strip = gui::FindWidget(page, "pStrip2");
    g_base.notice.Bind(gui::FindWidget(page, "pNotice"));
    void* dragged = gui::FindWidget(page, "pDragTile");
    g_base.dragged.Bind(dragged, nullptr);
    gui::SetVisible(gui::FindWidget(dragged, "pTileButton"), false);
    g_dragged = Selection{};
    g_drag.Forget();
    void* selection = gui::FindWidget(page, "pMothershipSel");
    gui::SetPanelColor(selection, kColorSelected);
    g_base.mothershipSelection.Bind(selection);
    g_base.mothership.Bind(gui::FindWidget(page, "pMothershipImage"));
    gui::SetClickHandler(gui::FindWidget(page, "pMothershipButton"), &OnHangar<fleet::kBaseUnit>);
    gui::SetClickHandler(gui::FindWidget(page, "pBaseSkinLeft"), &OnBaseSkin<-1>);
    gui::SetClickHandler(gui::FindWidget(page, "pBaseSkinRight"), &OnBaseSkin<1>);
    BindHangars(page, std::make_index_sequence<kMaxPilotSlots>());
    g_base.account.Bind(gui::FindWidget(page, "pAccount"));
    gui::SetClickHandler(gui::FindWidget(page, "pAutoEquip"), &OnAutoEquip);
    gui::SetClickHandler(gui::FindWidget(page, "pStrip"), &OnStrip);
    gui::SetClickHandler(gui::FindWidget(page, "pStarter"), &OnStarter);
    g_base.shopTab.Bind(page, "pTabShop", &OnBaseTab<false>);
    g_base.shipTab.Bind(page, "pTabShip", &OnBaseTab<true>);
    g_base.sheet.Bind(page, "pBaseSheet", BaseSlotHandlers(std::make_index_sequence<kSheetSlots>()));
    g_base.sheetFrame.Bind(gui::FindWidget(page, "pSheetFrame"));
    g_base.shopFrame.Bind(gui::FindWidget(page, "pShopFrame"));
    g_base.shopPanel.Bind(gui::FindWidget(page, "pShop"));
    BindShop(page, std::make_index_sequence<kShopTiles>());
    BindStock(page, std::make_index_sequence<kStockTiles>());
    BindFilters(page, std::make_index_sequence<kFilters>());
    g_base.shopLeft.Bind(gui::FindWidget(page, "pShopPageLeft"), &OnShopPage<-1>);
    g_base.shopRight.Bind(gui::FindWidget(page, "pShopPageRight"), &OnShopPage<1>);
    g_base.stockLeft.Bind(gui::FindWidget(page, "pGearPageLeft"), &OnStockPage<-1>);
    g_base.stockRight.Bind(gui::FindWidget(page, "pGearPageRight"), &OnStockPage<1>);
    void* infoTile = gui::FindWidget(page, "pInfoTile");
    g_base.infoTile.Bind(infoTile, nullptr);
    gui::SetVisible(gui::FindWidget(infoTile, "pTileButton"), false);
    g_base.infoTitle.Bind(gui::FindWidget(page, "pInfoTitle"));
    g_base.infoText.Bind(gui::FindWidget(page, "pInfoText"));
    g_base.infoNames.Bind(gui::FindWidget(page, "pInfoNames"));
    g_base.infoValues.Bind(gui::FindWidget(page, "pInfoValues"));
    g_base.infoSlots.Bind(gui::FindWidget(page, "pInfoSlots"));
    g_base.buy.Bind(gui::FindWidget(page, "pBuy"), &OnBuy);
    g_base.sell.Bind(gui::FindWidget(page, "pSell"), &OnSell);

    gui::SetText(gui::ItemLabel(gui::FindWidget(page, "pHangarCaption")), LocalizedOr("#UI_HangarCaption", "Hangar"));
    gui::SetText(gui::FindWidget(page, "pAccountHeaderText"), LocalizedOr("#UI_Account", Tr(Text::Budget)));
    g_base.shopTab.SetCaption(LocalizedOr("#UI_TradePost", "Shipyard"));
    g_base.shipTab.SetCaption(LocalizedOr("#UI_ShipInfoCaption", Tr(Text::Hull)));
    static constexpr const char* kFilterKeys[kFilters] = {"#UI_InvTabAll", "#UI_InvTabFighters", "#UI_InvTabGuns",
                                                          "#UI_InvTabMissiles", "#UI_InvTabSystems"};
    static constexpr const char* kFilterNames[kFilters] = {"All", "Fighters", "Guns", "Missiles", "Systems"};
    for (size_t i = 0; i < kFilters; ++i) g_base.filters[i].SetCaption(LocalizedOr(kFilterKeys[i], kFilterNames[i]));
}

void MoveCursorOnBasePage(gui::Point cursor) {
    g_drag.MoveCursor(cursor);
}

void UpdateBasePage(const SessionSnapshot& session) {
    UpdateDrag();
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    g_base.notice.Set(static_cast<int32_t>(g_noticeUntil - GetTickCount()) > 0 ? Tr(Text::NoSlot) : "");
    ShowUnitPicture(g_base.mothership, config, fleet::kBaseUnit);
    g_base.mothershipSelection.Set(g_unit == fleet::kBaseUnit);
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        ShowUnitPicture(g_base.hangars[i].ship, config, i + 1);
        ShowPilotPicture(g_base.hangars[i].pilot, config, i + 1);
        ShowPilotPicture(g_base.miniPilots[i], config, i + 1);
        g_base.hangars[i].selection.Set(g_unit == i + 1);
    }
    const uint32_t spent = SpentCredits();
    const bool over = spent > session.budgetCredits;
    g_base.account.Set((over ? "-" : "") + std::to_string(over ? spent - session.budgetCredits : session.budgetCredits - spent),
                       over ? kColorRed : kColorStd);

    for (size_t i = 0; i < kFilters; ++i) g_base.filters[i].SetActive(static_cast<size_t>(g_category) == i);
    ShowStock();
    g_base.shopTab.SetActive(!g_baseShowsShip);
    g_base.shipTab.SetActive(g_baseShowsShip);
    g_base.sheetFrame.Set(g_baseShowsShip);
    g_base.shopFrame.Set(!g_baseShowsShip);
    g_base.shopPanel.Set(!g_baseShowsShip);
    g_base.sheet.SetVisible(g_baseShowsShip);
    if (g_baseShowsShip) {
        g_base.sheet.Show(config, g_unit, MountedTarget());
        return;
    }
    ShowShop(session.budgetCredits);
    ShowInfo(session.budgetCredits);
}

}
