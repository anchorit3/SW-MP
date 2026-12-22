#include "LobbyText.h"

#include "GuiKit.h"

#include <iterator>

namespace swmp::lobby {

namespace {

struct Entry {
    Text        id;
    const char* english;
    const char* polish;
};

constexpr Entry kEntries[] = {
    {Text::Title, "Multiplayer lobby", "Lobby multiplayer"},
    {Text::PlayerName, "Player name", "Nazwa gracza"},
    {Text::HostIp, "Host IP address", "Adres IP hosta"},
    {Text::Port, "Port", "Port"},
    {Text::HintEdit, "Click a field to type, Tab moves between fields, Esc goes back",
     "Kliknij pole, aby pisać. Tab zmienia pole, Esc wraca do menu"},
    {Text::Host, "Host game", "Załóż grę"},
    {Text::Join, "Join game", "Dołącz do gry"},
    {Text::Disconnect, "Disconnect", "Rozłącz"},
    {Text::Cancel, "Cancel", "Anuluj"},
    {Text::Mode, "Mode", "Tryb"},
    {Text::ModeCoop, "co-op, pirate waves", "co-op, fale piratów"},
    {Text::ModeDuel, "1v1 arena", "arena 1 na 1"},
    {Text::Budget, "Budget", "Budżet"},
    {Text::EditFleet, "Edit fleet", "Edytuj flotę"},
    {Text::Ready, "I am ready", "Zgłoś gotowość"},
    {Text::NotReady, "Cancel ready", "Cofnij gotowość"},
    {Text::Start, "Start match", "Rozpocznij grę"},
    {Text::Back, "Back", "Powrót"},
    {Text::StatusIdle, "Not connected", "Brak połączenia"},
    {Text::StatusHosting, "Hosting, waiting for a player", "Gra założona, czekam na gracza"},
    {Text::StatusConnecting, "Connecting to the host...", "Łączenie z hostem..."},
    {Text::StatusConnected, "Connected", "Połączono"},
    {Text::StatusFailed, "Could not connect or connection lost", "Nie udało się połączyć lub zerwano połączenie"},
    {Text::YourAddress, "Your address", "Twój adres"},
    {Text::You, "You", "Ty"},
    {Text::Partner, "Partner", "Partner"},
    {Text::PartnerWaiting, "nobody here yet", "jeszcze nikogo nie ma"},
    {Text::Pilots, "pilots", "piloci"},
    {Text::StateReady, "READY", "GOTOWOŚĆ ZGŁOSZONA"},
    {Text::StateNotReady, "not ready", "brak gotowości"},
    {Text::StateOverBudget, "over budget", "przekroczony budżet"},
    {Text::NextReady, "Set up your fleet, then report ready", "Przygotuj flotę i zgłoś gotowość"},
    {Text::PartnerLeft, "The match ended, your partner left it", "Mecz przerwany, partner go opuścił"},
    {Text::NextFixBudget, "Your fleet is too expensive, edit it", "Twoja flota jest za droga, popraw ją"},
    {Text::NextWaitPartner, "Waiting for your partner to be ready", "Czekam na gotowość partnera"},
    {Text::NextWaitHost, "Both ready, the host can start", "Obie strony gotowe, host może zacząć"},
    {Text::NextStart, "Both ready, start the match", "Obie strony gotowe, rozpocznij grę"},
    {Text::VersionMismatch, "Partner uses a different mod version", "Partner ma inną wersję moda"},
    {Text::ChatHint, "Chat: type a message and press Enter", "Czat: wpisz wiadomość i naciśnij Enter"},
    {Text::FleetTitle, "Fleet", "Flota"},
    {Text::FleetSpent, "Spent", "Wydano"},
    {Text::FleetOver, "Over budget", "Przekroczono budżet"},
    {Text::Mothership, "Mothership", "Statek-baza"},
    {Text::EmptySlot, "empty", "pusty"},
    {Text::UnitCost, "Cost", "Koszt"},
    {Text::EmptyHint, "Empty slot, add a pilot to use it", "Pusty slot, dodaj pilota"},
    {Text::AddPilot, "Add pilot", "Dodaj pilota"},
    {Text::RemovePilot, "Remove pilot", "Usuń pilota"},
    {Text::AutoEquip, "Auto-equip", "Dobierz sprzęt"},
    {Text::Strip, "Strip modules", "Zdejmij moduły"},
    {Text::StarterFleet, "Starter fleet", "Flota startowa"},
    {Text::BackToLobby, "Back to lobby", "Wróć do lobby"},
    {Text::Commander, "Commander", "Dowódca"},
    {Text::Pilot, "Pilot", "Pilot"},
    {Text::Variant, "Look", "Wygląd"},
    {Text::Hull, "Hull", "Kadłub"},
    {Text::Skin, "Paint", "Malowanie"},
    {Text::Turret, "Turret", "Wieżyczka"},
    {Text::System, "System", "System"},
    {Text::BigGun, "Heavy gun", "Ciężkie działo"},
    {Text::SmallGun, "Light gun", "Lekkie działo"},
    {Text::Rocket, "Missiles", "Rakiety"},
    {Text::EmptyModule, "empty", "pusto"},
};

static_assert(std::size(kEntries) == static_cast<size_t>(Text::Count));

constexpr bool EntriesFollowTheEnum() {
    for (size_t i = 0; i < std::size(kEntries); ++i) {
        if (kEntries[i].id != static_cast<Text>(i)) return false;
    }
    return true;
}
static_assert(EntriesFollowTheEnum());

constexpr const char* kPolishFactions[][2] = {
    {"Player", "Gracz"}, {"Pirates", "Piraci"}, {"Navy", "Marynarka"}, {"Wolf", "Wilk"},
};

bool g_polish = false;

}

void DetectLanguage() {
    g_polish = gui::Localize("#UI_Quit").rfind("Wyj", 0) == 0;
}

bool IsPolish() {
    return g_polish;
}

const char* Tr(Text id) {
    const Entry& entry = kEntries[static_cast<size_t>(id)];
    return g_polish ? entry.polish : entry.english;
}

std::string Credits(uint32_t amount) {
    std::string text = std::to_string(amount);
    for (int position = static_cast<int>(text.size()) - 3; position > 0; position -= 3) text.insert(position, " ");
    return text + (g_polish ? " Kr" : " Cr");
}

std::string FactionName(const std::string& factionDisplayName) {
    if (g_polish) {
        for (const auto& [english, polish] : kPolishFactions) {
            if (factionDisplayName == english) return polish;
        }
    }
    return factionDisplayName;
}

}
