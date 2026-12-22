#include "GuiKit.h"
#include "LobbyModel.h"
#include "LobbyScreen.h"
#include "LobbyText.h"

#include "../game/FleetEditor.h"

#include <array>
#include <cstring>
#include <utility>

namespace swmp::lobby {

namespace {

enum Action { kToggleUnit, kAutoEquip, kStrip, kStarter, kBack, kActionCount };

struct RowWidgets {
    gui::MenuItem previous;
    gui::MenuItem next;
    gui::TextSlot label;
    gui::TextSlot value;
};

struct FleetView {
    std::array<gui::MenuItem, fleet::kUnitCount> units;
    std::array<gui::MenuItem, kActionCount>      actions;
    std::array<RowWidgets, fleet::kMaxRows>      rows;
    gui::TextSlot title;
    gui::TextSlot spent;
    gui::TextSlot over;
    gui::TextSlot unitTitle;
    gui::TextSlot unitCost;
};

FleetView g_view;
size_t    g_unit = fleet::kBaseUnit;

std::string LocalizedOr(const std::string& key, const std::string& fallback) {
    const std::string text = gui::Localize(key);
    return text.empty() ? fallback : text;
}

std::string PilotName(const fleet::RowValue& pilot) {
    return LocalizedOr("#M_pilot_Name_" + pilot.xmlName, pilot.displayName);
}

std::string HullName(const fleet::RowValue& hull) {
    std::string key = hull.xmlName;
    const size_t suffix = key.rfind("_pl0");
    if (suffix != std::string::npos) key.erase(suffix);
    if (!key.empty() && key.back() == '0') key.pop_back();
    return LocalizedOr("#M_Name_" + key, hull.displayName);
}

std::string ValueText(fleet::Field field, const fleet::RowValue& value) {
    switch (field) {
    case fleet::Field::Commander:
        return value.index == 0 ? Tr(Text::Commander) : PilotName(value);
    case fleet::Field::Pilot:
        return PilotName(value);
    case fleet::Field::Hull:
        return HullName(value);
    case fleet::Field::Skin:
        return FactionName(value.displayName);
    case fleet::Field::BaseHull:
    case fleet::Field::PilotVariant:
        return value.displayName;
    default:
        return value.index == 0 ? Tr(Text::EmptyModule) : LocalizedOr("#M_Name_" + value.xmlName, value.displayName);
    }
}

std::string LabelText(const fleet::Row& row) {
    const auto numbered = [&](Text id) { return std::string(Tr(id)) + " " + std::to_string(row.slot + 1); };
    switch (row.field) {
    case fleet::Field::Commander:    return Tr(Text::Commander);
    case fleet::Field::Pilot:        return Tr(Text::Pilot);
    case fleet::Field::PilotVariant: return Tr(Text::Variant);
    case fleet::Field::BaseHull:
    case fleet::Field::Skin:         return Tr(Text::Skin);
    case fleet::Field::Hull:         return Tr(Text::Hull);
    case fleet::Field::Turret:       return numbered(Text::Turret);
    case fleet::Field::BaseSystem:
    case fleet::Field::System:       return numbered(Text::System);
    case fleet::Field::BigGun:       return numbered(Text::BigGun);
    case fleet::Field::SmallGun:     return numbered(Text::SmallGun);
    case fleet::Field::Rocket:       return numbered(Text::Rocket);
    }
    return {};
}

std::string UnitName(const PlayerFleetConfig& config, size_t unit) {
    if (unit == fleet::kBaseUnit) return Tr(Text::Mothership);
    const std::string number = std::to_string(unit) + ". ";
    if (!fleet::IsUnitActive(config, unit)) return number + Tr(Text::EmptySlot);
    return number + PilotName(fleet::ReadRow(config, unit, {fleet::Field::Pilot, 0})) + ", " +
           HullName(fleet::ReadRow(config, unit, {fleet::Field::Hull, 0}));
}

template <typename Edit>
void EditFleet(Edit edit) {
    PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    edit(config);
    ApplyFleetEdit(config);
}

template <size_t Unit>
void __cdecl OnUnit(void*) {
    g_unit = Unit;
}

template <size_t RowIndex, int Step>
void __cdecl OnStep(void*) {
    EditFleet([](PlayerFleetConfig& config) {
        const auto rows = fleet::RowsForUnit(config, g_unit);
        if (RowIndex < rows.size()) fleet::StepRow(config, g_unit, rows[RowIndex], Step);
    });
}

void __cdecl OnToggleUnit(void*) {
    EditFleet([](PlayerFleetConfig& config) { fleet::ToggleUnit(config, g_unit); });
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
}

template <size_t... Unit>
void BindUnits(void* menu, std::index_sequence<Unit...>) {
    (g_view.units[Unit].Bind(menu, static_cast<int>(Unit), &OnUnit<Unit>), ...);
}

template <size_t... Index>
void BindRows(void* previousMenu, void* nextMenu, std::index_sequence<Index...>) {
    (g_view.rows[Index].previous.Bind(previousMenu, static_cast<int>(Index), &OnStep<Index, -1>), ...);
    (g_view.rows[Index].next.Bind(nextMenu, static_cast<int>(Index), &OnStep<Index, 1>), ...);
}

void Bind(void* window) {
    g_view = FleetView{};
    BindUnits(gui::FindWidget(window, "pFleetUnits"), std::make_index_sequence<fleet::kUnitCount>());
    BindRows(gui::FindWidget(window, "pFleetPrev"), gui::FindWidget(window, "pFleetNext"),
             std::make_index_sequence<fleet::kMaxRows>());
    for (size_t i = 0; i < fleet::kMaxRows; ++i) {
        const std::string suffix = std::to_string(i);
        g_view.rows[i].label.Bind(gui::FindWidget(window, ("pRowLabel" + suffix).c_str()));
        g_view.rows[i].value.Bind(gui::FindWidget(window, ("pRowValue" + suffix).c_str()));
    }

    void* actions = gui::FindWidget(window, "pFleetActions");
    g_view.actions[kToggleUnit].Bind(actions, kToggleUnit, &OnToggleUnit);
    g_view.actions[kAutoEquip].Bind(actions, kAutoEquip, &OnAutoEquip);
    g_view.actions[kStrip].Bind(actions, kStrip, &OnStrip);
    g_view.actions[kStarter].Bind(actions, kStarter, &OnStarter);
    g_view.actions[kBack].Bind(actions, kBack, nullptr);

    g_view.title.Bind(gui::FindWidget(window, "pFleetTitle"));
    g_view.spent.Bind(gui::FindWidget(window, "pFleetSpent"));
    g_view.over.Bind(gui::FindWidget(window, "pFleetOver"));
    g_view.unitTitle.Bind(gui::FindWidget(window, "pUnitTitle"));
    g_view.unitCost.Bind(gui::FindWidget(window, "pUnitCost"));
    g_view.title.Set(Tr(Text::FleetTitle));
}

void Update() {
    const SessionSnapshot session = MpSession::GetSnapshot();
    KeepStarterFleetInSync(session);
    const PlayerFleetConfig config = MpSession::GetLocalFleetConfig();
    const bool active = fleet::IsUnitActive(config, g_unit);

    const std::string spent = Credits(ComputeFleetCost(config)) + " / " + Credits(session.budgetCredits);
    const bool over = IsOverBudget(session);
    g_view.spent.Set(over ? "" : std::string(Tr(Text::FleetSpent)) + ": " + spent);
    g_view.over.Set(over ? std::string(Tr(Text::FleetOver)) + ": " + spent : "");

    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) {
        g_view.units[unit].SetCaption((unit == g_unit ? "> " : "") + UnitName(config, unit));
    }
    g_view.unitTitle.Set(UnitName(config, g_unit));
    g_view.unitCost.Set(active ? std::string(Tr(Text::UnitCost)) + ": " + Credits(fleet::UnitCost(config, g_unit))
                               : Tr(Text::EmptyHint));

    const auto rows = fleet::RowsForUnit(config, g_unit);
    for (size_t i = 0; i < fleet::kMaxRows; ++i) {
        RowWidgets& widgets = g_view.rows[i];
        const bool used = i < rows.size();
        widgets.previous.SetVisible(used);
        widgets.next.SetVisible(used);
        if (!used) {
            widgets.label.Set("");
            widgets.value.Set("");
            continue;
        }
        const fleet::RowValue value = fleet::ReadRow(config, g_unit, rows[i]);
        widgets.label.Set(LabelText(rows[i]));
        widgets.value.Set(ValueText(rows[i].field, value) + (value.cost ? "  (" + Credits(value.cost) + ")" : ""));
    }

    g_view.actions[kToggleUnit].SetCaption(Tr(active && g_unit != fleet::kBaseUnit ? Text::RemovePilot : Text::AddPilot));
    g_view.actions[kToggleUnit].SetEnabled(g_unit != fleet::kBaseUnit);
    g_view.actions[kAutoEquip].SetCaption(Tr(Text::AutoEquip));
    g_view.actions[kAutoEquip].SetEnabled(active);
    g_view.actions[kStrip].SetCaption(Tr(Text::Strip));
    g_view.actions[kStrip].SetEnabled(active);
    g_view.actions[kStarter].SetCaption(Tr(Text::StarterFleet));
    g_view.actions[kBack].SetCaption(Tr(Text::BackToLobby));
}

}

const ScreenDefinition& FleetScreen() {
    static constexpr ScreenDefinition definition{"DATA\\GUI\\SwMpFleet.scr", "SwMpFleet", &Bind, &Update, &SaveProfile};
    return definition;
}

}
