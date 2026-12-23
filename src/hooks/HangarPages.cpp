#include "LobbyModel.h"
#include "LobbyPages.h"
#include "LobbyText.h"
#include "LobbyTiles.h"

#include "../game/ItemArt.h"

#include <algorithm>
#include <array>
#include <utility>

namespace swmp::lobby {

namespace {

constexpr size_t kShopTiles = 15;
constexpr size_t kGearTiles = 8;
constexpr size_t kRosterTiles = 18;
constexpr size_t kFilters = 5;
constexpr size_t kSheetSlots = 9;
constexpr size_t kNothing = static_cast<size_t>(-1);
constexpr size_t kLongestStory = 215;
constexpr size_t kLongestDescription = 270;

struct HangarTile {
    gui::Visibility selection;
    gui::Picture    ship;
    gui::Picture    pilot;
};

struct TeamView {
    std::array<PilotTile, fleet::kUnitCount> units;
    std::array<PilotTile, kRosterTiles>      roster;
    gui::TextSlot   commander;
    gui::TextSlot   about;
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
    gui::Visibility mothershipSelection;
    gui::Picture    mothership;
    std::array<gui::Picture, kMaxPilotSlots> miniPilots;
    std::array<HangarTile, kMaxPilotSlots>   hangars;
    gui::TextSlot   account;
    gui::TextSlot   stripTitle;
    PageTab         shopTab;
    PageTab         shipTab;
    ShipSheetView   sheet;
    gui::Visibility sheetFrame;
    gui::Visibility shopFrame;
    gui::Visibility shopPanel;
    std::array<ItemTile, kShopTiles> shop;
    std::array<ItemTile, kGearTiles> gear;
    std::array<PageTab, kFilters>    filters;
    gui::Button     shopLeft;
    gui::Button     shopRight;
    gui::Button     gearLeft;
    gui::Button     gearRight;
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
bool            g_baseShowsShip = false;
fleet::Category g_category = fleet::Category::All;
size_t          g_shopPage = 0;
size_t          g_gearPage = 0;
size_t          g_shopItem = 0;
fleet::Row      g_target{fleet::Field::Hull, fleet::kNoSlot};

template <typename Edit>
void EditFleet(Edit edit) {
    PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    edit(config);
    ApplyFleetEdit(config);
}

bool HasTarget() {
    return g_target.slot != fleet::kNoSlot;
}

void ClearTarget() {
    g_target = {fleet::Field::Hull, fleet::kNoSlot};
}

void SelectUnit(size_t unit) {
    if (unit != g_unit) {
        g_shopPage = 0;
        g_gearPage = 0;
        g_shopItem = 0;
    }
    g_unit = unit;
    ClearTarget();
}

void SelectCategory(fleet::Category category) {
    g_category = category;
    g_shopPage = 0;
    g_gearPage = 0;
    g_shopItem = 0;
}

std::vector<fleet::ShopItem> VisibleShop(const PlayerFleetConfig& config) {
    return fleet::ShopItems(config, g_unit, g_category);
}

std::vector<fleet::Row> VisibleGear(const PlayerFleetConfig& config) {
    std::vector<fleet::Row> rows = fleet::ModuleRows(config, g_unit);
    rows.erase(std::remove_if(rows.begin(), rows.end(), [](const fleet::Row& row) {
                   return g_category != fleet::Category::All && g_category != fleet::CategoryOf(row.field);
               }), rows.end());
    return rows;
}

void AimAt(const PlayerFleetConfig& config, fleet::Row row) {
    if (row.slot == fleet::kNoSlot) return;
    g_target = row;
    if (g_category != fleet::Category::All && g_category != fleet::CategoryOf(row.field)) SelectCategory(fleet::CategoryOf(row.field));
    const auto items = VisibleShop(config);
    const auto first = std::find_if(items.begin(), items.end(), [&](const fleet::ShopItem& item) { return item.field == row.field; });
    if (first == items.end()) return;
    g_shopItem = kNothing;
    g_shopPage = static_cast<size_t>(first - items.begin()) / kShopTiles;
}

size_t PreferredSlot(fleet::Field field) {
    return HasTarget() && g_target.field == field ? g_target.slot : fleet::kNoSlot;
}

template <size_t Unit>
void __cdecl OnUnit(void*) {
    SelectUnit(Unit);
}

template <size_t Index>
void __cdecl OnRoster(void*) {
    EditFleet([](PlayerFleetConfig& config) {
        const auto field = g_unit == fleet::kBaseUnit ? fleet::Field::Commander : fleet::Field::Pilot;
        fleet::Assign(config, g_unit, {field, 0}, Index);
    });
}

template <size_t Place>
void __cdecl OnSheetSlot(void*) {
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const fleet::Row row = ShipSheetView::RowAt(config, g_unit, Place);
    if (row.slot != fleet::kNoSlot) SelectCategory(fleet::CategoryOf(row.field));
    AimAt(config, row);
    g_baseShowsShip = false;
    OpenPage(Page::Base);
}

template <size_t Index>
void __cdecl OnShopItem(void*) {
    g_shopItem = g_shopPage * kShopTiles + Index;
    const auto items = VisibleShop(MpSession::GetLocalFleetConfig());
    if (g_shopItem < items.size() && items[g_shopItem].field != g_target.field) ClearTarget();
}

template <size_t Index>
void __cdecl OnGear(void*) {
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const auto rows = VisibleGear(config);
    const size_t index = g_gearPage * kGearTiles + Index;
    if (index < rows.size()) AimAt(config, rows[index]);
    g_baseShowsShip = false;
}

template <size_t Index>
void __cdecl OnFilter(void*) {
    SelectCategory(static_cast<fleet::Category>(Index));
    ClearTarget();
    g_baseShowsShip = false;
}

template <int Step>
void __cdecl OnSkin(void*) {
    EditFleet([](PlayerFleetConfig& config) {
        if (g_unit != fleet::kBaseUnit) fleet::StepRow(config, g_unit, {fleet::Field::Skin, 0}, Step);
    });
}

template <int Step>
void __cdecl OnBaseSkin(void*) {
    SelectUnit(fleet::kBaseUnit);
    EditFleet([](PlayerFleetConfig& config) { fleet::StepRow(config, fleet::kBaseUnit, {fleet::Field::BaseHull, 0}, Step); });
}

template <int Step>
void __cdecl OnShopPage(void*) {
    g_shopPage += Step;
}

template <int Step>
void __cdecl OnGearPage(void*) {
    g_gearPage += Step;
}

template <bool ShowShip>
void __cdecl OnTeamTab(void*) {
    g_teamShowsShip = ShowShip;
}

template <bool ShowShip>
void __cdecl OnBaseTab(void*) {
    g_baseShowsShip = ShowShip;
}

void __cdecl OnLook(void*) {
    EditFleet([](PlayerFleetConfig& config) { fleet::StepRow(config, g_unit, {fleet::Field::PilotVariant, 0}, 1); });
}

void __cdecl OnToggleUnit(void*) {
    EditFleet([](PlayerFleetConfig& config) { fleet::ToggleUnit(config, g_unit); });
    ClearTarget();
}

void __cdecl OnAutoEquip(void*) {
    const uint32_t budget = MpSession::GetSnapshot().budgetCredits;
    EditFleet([budget](PlayerFleetConfig& config) { fleet::AutoEquipUnit(config, g_unit, budget); });
}

void __cdecl OnStrip(void*) {
    EditFleet([](PlayerFleetConfig& config) { fleet::StripUnit(config, g_unit); });
}

void __cdecl OnStarter(void*) {
    ResetToStarterFleet();
    ClearTarget();
}

void __cdecl OnBuy(void*) {
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const auto items = VisibleShop(config);
    if (g_shopItem >= items.size()) return;
    const fleet::ShopItem item = items[g_shopItem];
    EditFleet([&item](PlayerFleetConfig& edited) { fleet::Purchase(edited, g_unit, item, PreferredSlot(item.field)); });
    ClearTarget();
}

void __cdecl OnSell(void*) {
    if (!HasTarget()) return;
    EditFleet([](PlayerFleetConfig& config) { fleet::Assign(config, g_unit, g_target, 0); });
}

template <size_t... I>
std::array<gui::ClickHandler, sizeof...(I)> SheetHandlers(std::index_sequence<I...>) {
    return {&OnSheetSlot<I>...};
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
    void* selection = gui::FindWidget(tile, "pHangarSel");
    gui::SetPanelColor(selection, kColorSelected);
    g_base.hangars[Index].selection.Bind(selection);
    g_base.hangars[Index].ship.Bind(gui::FindWidget(tile, "pHangarShip"));
    g_base.hangars[Index].pilot.Bind(gui::FindWidget(tile, "pHangarPilot"));
    gui::SetText(gui::FindWidget(tile, "pHangarNumber"), std::to_string(Index + 1));
    gui::SetClickHandler(gui::FindWidget(tile, "pHangarButton"), &OnUnit<Index + 1>);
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
void BindGear(void* page, std::index_sequence<I...>) {
    (g_base.gear[I].Bind(gui::FindWidget(page, ("pGear" + std::to_string(I)).c_str()), &OnGear<I>), ...);
}

template <size_t... I>
void BindFilters(void* page, std::index_sequence<I...>) {
    (g_base.filters[I].Bind(page, "pFilter" + std::to_string(I), &OnFilter<I>), ...);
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

void ShowInfo(const PlayerFleetConfig& config, const std::vector<fleet::ShopItem>& items, uint32_t budget) {
    const bool offered = g_shopItem < items.size();
    const fleet::RowValue mounted = HasTarget() ? fleet::ReadRow(config, g_unit, g_target) : fleet::RowValue{};
    const bool owned = !offered && HasTarget() && mounted.index != 0;
    g_base.buy.SetVisible(offered);
    g_base.sell.SetVisible(owned);
    if (offered) {
        const fleet::ShopItem& item = items[g_shopItem];
        const uint32_t after = fleet::CostAfterPurchase(config, g_unit, item, PreferredSlot(item.field));
        g_base.infoTile.ShowItem(item.field, item.value, false, kColorStd);
        g_base.buy.SetEnabled(after <= budget);
        ShowItemDetails(item);
    } else if (owned) {
        g_base.infoTile.ShowItem(g_target.field, mounted, false, kColorStd);
        ShowItemDetails({g_target.field, mounted});
    } else {
        g_base.infoTile.Hide();
        g_base.infoTitle.Set(HasTarget() ? FieldName(g_target.field) : "");
        g_base.infoText.Set(Tr(HasTarget() ? Text::PickModule : Text::ShopHint));
        g_base.infoNames.Set("");
        g_base.infoValues.Set("");
        g_base.infoSlots.Set("");
    }
}

void ShowShop(const PlayerFleetConfig& config, const std::vector<fleet::ShopItem>& items, uint32_t budget) {
    const size_t pages = (std::max<size_t>)(1, (items.size() + kShopTiles - 1) / kShopTiles);
    g_shopPage = (std::min)(g_shopPage, pages - 1);
    g_base.shopLeft.SetEnabled(g_shopPage > 0);
    g_base.shopRight.SetEnabled(g_shopPage + 1 < pages);
    for (size_t i = 0; i < kShopTiles; ++i) {
        const size_t index = g_shopPage * kShopTiles + i;
        if (index >= items.size()) {
            g_base.shop[i].Hide();
            continue;
        }
        const fleet::ShopItem& item = items[index];
        const bool affordable = fleet::CostAfterPurchase(config, g_unit, item, PreferredSlot(item.field)) <= budget;
        g_base.shop[i].ShowItem(item.field, item.value, index == g_shopItem, affordable ? kColorStd : kColorRed);
    }
}

std::string UnitName(const PlayerFleetConfig& config) {
    return g_unit == fleet::kBaseUnit ? Tr(Text::Mothership) : HullName(HullOf(config, g_unit));
}

void ShowGear(const PlayerFleetConfig& config) {
    const auto rows = VisibleGear(config);
    const size_t pages = (std::max<size_t>)(1, (rows.size() + kGearTiles - 1) / kGearTiles);
    g_gearPage = (std::min)(g_gearPage, pages - 1);
    g_base.gearLeft.SetEnabled(g_gearPage > 0);
    g_base.gearRight.SetEnabled(g_gearPage + 1 < pages);
    for (size_t i = 0; i < kGearTiles; ++i) {
        const size_t index = g_gearPage * kGearTiles + i;
        if (index >= rows.size()) {
            g_base.gear[i].Hide();
            continue;
        }
        const fleet::Row row = rows[index];
        const fleet::RowValue value = fleet::ReadRow(config, g_unit, row);
        const bool selected = row.field == g_target.field && row.slot == g_target.slot;
        if (value.index == 0) {
            g_base.gear[i].ShowEmpty(row.field, selected);
        } else {
            g_base.gear[i].ShowItem(row.field, value, selected, kColorStd);
        }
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
    g_team.rosterTitle.Bind(gui::FindWidget(page, "pRosterTitle"));
    g_team.pilotsTab.Bind(page, "pTabPilots", &OnTeamTab<false>);
    g_team.shipTab.Bind(page, "pTabTeamShip", &OnTeamTab<true>);
    g_team.sheet.Bind(page, "pTeamSheet", SheetHandlers(std::make_index_sequence<kSheetSlots>()));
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
    g_team.pilotsTab.SetActive(!g_teamShowsShip);
    g_team.shipTab.SetActive(g_teamShowsShip);
    g_team.rosterPanel.Set(!g_teamShowsShip);
    g_team.sheet.SetVisible(g_teamShowsShip);
    if (g_teamShowsShip) {
        g_team.sheet.Show(config, g_unit, g_target);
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
    void* selection = gui::FindWidget(page, "pMothershipSel");
    gui::SetPanelColor(selection, kColorSelected);
    g_base.mothershipSelection.Bind(selection);
    g_base.mothership.Bind(gui::FindWidget(page, "pMothershipImage"));
    gui::SetClickHandler(gui::FindWidget(page, "pMothershipButton"), &OnUnit<fleet::kBaseUnit>);
    gui::SetClickHandler(gui::FindWidget(page, "pBaseSkinLeft"), &OnBaseSkin<-1>);
    gui::SetClickHandler(gui::FindWidget(page, "pBaseSkinRight"), &OnBaseSkin<1>);
    BindHangars(page, std::make_index_sequence<kMaxPilotSlots>());
    g_base.account.Bind(gui::FindWidget(page, "pAccount"));
    g_base.stripTitle.Bind(gui::FindWidget(page, "pStripTitle"));
    gui::SetClickHandler(gui::FindWidget(page, "pAutoEquip"), &OnAutoEquip);
    gui::SetClickHandler(gui::FindWidget(page, "pStrip"), &OnStrip);
    gui::SetClickHandler(gui::FindWidget(page, "pStarter"), &OnStarter);
    g_base.shopTab.Bind(page, "pTabShop", &OnBaseTab<false>);
    g_base.shipTab.Bind(page, "pTabShip", &OnBaseTab<true>);
    g_base.sheet.Bind(page, "pBaseSheet", SheetHandlers(std::make_index_sequence<kSheetSlots>()));
    g_base.sheetFrame.Bind(gui::FindWidget(page, "pSheetFrame"));
    g_base.shopFrame.Bind(gui::FindWidget(page, "pShopFrame"));
    g_base.shopPanel.Bind(gui::FindWidget(page, "pShop"));
    BindShop(page, std::make_index_sequence<kShopTiles>());
    BindGear(page, std::make_index_sequence<kGearTiles>());
    BindFilters(page, std::make_index_sequence<kFilters>());
    g_base.shopLeft.Bind(gui::FindWidget(page, "pShopPageLeft"), &OnShopPage<-1>);
    g_base.shopRight.Bind(gui::FindWidget(page, "pShopPageRight"), &OnShopPage<1>);
    g_base.gearLeft.Bind(gui::FindWidget(page, "pGearPageLeft"), &OnGearPage<-1>);
    g_base.gearRight.Bind(gui::FindWidget(page, "pGearPageRight"), &OnGearPage<1>);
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

void UpdateBasePage(const PlayerFleetConfig& config, const SessionSnapshot& session) {
    ShowUnitPicture(g_base.mothership, config, fleet::kBaseUnit);
    g_base.mothershipSelection.Set(g_unit == fleet::kBaseUnit);
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        ShowUnitPicture(g_base.hangars[i].ship, config, i + 1);
        ShowPilotPicture(g_base.hangars[i].pilot, config, i + 1);
        ShowPilotPicture(g_base.miniPilots[i], config, i + 1);
        g_base.hangars[i].selection.Set(g_unit == i + 1);
    }
    const uint32_t spent = ComputeFleetCost(config);
    const bool over = spent > session.budgetCredits;
    g_base.account.Set((over ? "-" : "") + std::to_string(over ? spent - session.budgetCredits : session.budgetCredits - spent),
                       over ? kColorRed : kColorStd);

    for (size_t i = 0; i < kFilters; ++i) g_base.filters[i].SetActive(static_cast<size_t>(g_category) == i);
    g_base.stripTitle.Set(fleet::IsUnitActive(config, g_unit) ? UnitName(config) : "");
    ShowGear(config);
    g_base.shopTab.SetActive(!g_baseShowsShip);
    g_base.shipTab.SetActive(g_baseShowsShip);
    g_base.sheetFrame.Set(g_baseShowsShip);
    g_base.shopFrame.Set(!g_baseShowsShip);
    g_base.shopPanel.Set(!g_baseShowsShip);
    g_base.sheet.SetVisible(g_baseShowsShip);
    if (g_baseShowsShip) {
        g_base.sheet.Show(config, g_unit, g_target);
        return;
    }
    const auto items = VisibleShop(config);
    ShowShop(config, items, session.budgetCredits);
    ShowInfo(config, items, session.budgetCredits);
}

}
