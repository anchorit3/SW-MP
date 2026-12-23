#include "LobbyText.h"

#include "GuiKit.h"

#include "../game/HangarCatalog.h"

#include <iterator>

namespace swmp::lobby {

namespace {

struct Entry {
    Text        id;
    const char* english;
    const char* polish;
};

constexpr Entry kEntries[] = {
    {Text::Title, "Lobby", "Lobby"},
    {Text::LobbyTitle, "Multiplayer", "Gra wieloosobowa"},
    {Text::PlayerName, "Player name", "Nazwa gracza"},
    {Text::HostIp, "Host IP address", "Adres IP hosta"},
    {Text::Port, "Port", "Port"},
    {Text::HintEdit, "Enter your name and host or join a game", "Wpisz swoją nazwę, potem załóż grę albo dołącz"},
    {Text::Host, "Host game", "Załóż grę"},
    {Text::Join, "Join game", "Dołącz"},
    {Text::Cancel, "Cancel", "Anuluj"},
    {Text::ModeCoop, "Co-op, pirate waves", "Co-op, fale piratów"},
    {Text::ModeDuel, "1v1 arena", "Arena 1 na 1"},
    {Text::ModeCampaign, "Co-op campaign", "Kampania Co-op"},
    {Text::Budget, "Budget", "Budżet"},
    {Text::Ready, "Ready", "Gotowe"},
    {Text::Start, "Start", "Start"},
    {Text::Back, "Back", "Wstecz"},
    {Text::StatusHosting, "Hosting, waiting for a player", "Gra założona, czekam na gracza"},
    {Text::StatusConnecting, "Connecting to the host...", "Łączenie z hostem..."},
    {Text::StatusFailed, "Could not connect or connection lost", "Nie udało się połączyć lub zerwano połączenie"},
    {Text::YourAddress, "Your address", "Twój adres"},
    {Text::Connection, "Connection", "Połączenie"},
    {Text::You, "You", "Ty"},
    {Text::Partner, "Partner", "Partner"},
    {Text::PartnerWaiting, "nobody here yet", "jeszcze nikogo nie ma"},
    {Text::Pilots, "Pilots", "Piloci"},
    {Text::StateReady, "Ready", "Zgłoszona gotowość"},
    {Text::StateNotReady, "Not ready", "Brak gotowości"},
    {Text::StateOverBudget, "Over budget", "Przekroczony budżet"},
    {Text::Money, "Finances", "Finanse"},
    {Text::MoneyRows, "Mode|Budget|Spent|Left", "Tryb|Budżet|Wydano|Pozostało"},
    {Text::CampaignRows, "Mode|Save|P1|P2", "Tryb|Zapis|Gracz 1|Gracz 2"},
    {Text::CampaignContract, "Contract", "Kontrakt"},
    {Text::CampaignNew, "New", "Nowa"},
    {Text::CampaignDebt, "Debt active! Repay debt first.", "Aktywny dług! Najpierw spłać dług."},
    {Text::CampaignReward, "Reward", "Nagroda"},
    {Text::CampaignSyncing, "Syncing campaign save...", "Synchronizacja zapisu kampanii..."},
    {Text::CampaignDifferentSave, "Partner has a different campaign save", "Zapis partnera należy do innej kampanii"},
    {Text::CampaignClientNewer, "Partner has a newer campaign save", "Partner ma nowszy zapis kampanii"},
    {Text::CampaignConflict, "Campaign save conflict - copies diverged", "Konflikt zapisów kampanii - kopie się różnią"},
    {Text::CampaignSyncError, "Campaign save sync failed", "Błąd synchronizacji zapisu kampanii"},
    {Text::NextFleetMeanwhile, "You can set up your fleet in the meantime", "W międzyczasie możesz przygotować flotę"},
    {Text::NextReady, "Set up your fleet, then report ready", "Przygotuj flotę i zgłoś gotowość"},
    {Text::PartnerLeft, "The match ended, your partner left it", "Mecz przerwany, partner go opuścił"},
    {Text::PartnerDisconnected, "The match ended, connection to your partner was lost", "Mecz przerwany, utracono połączenie z partnerem"},
    {Text::NextFixBudget, "Your fleet is too expensive, change it", "Twoja flota jest za droga, popraw ją"},
    {Text::NextWaitPartner, "Waiting for your partner to be ready", "Czekam na gotowość partnera"},
    {Text::NextWaitHost, "Both ready, the host can start", "Obie strony gotowe, host może zacząć"},
    {Text::NextStart, "Both ready, start the match", "Obie strony gotowe, rozpocznij grę"},
    {Text::VersionMismatch, "Partner uses a different mod version", "Partner ma inną wersję moda"},
    {Text::News, "Messages", "Wiadomości"},
    {Text::ChatHint, "Type a message and press Enter", "Wpisz wiadomość i naciśnij Enter"},
    {Text::ChatOffline, "Messages work once a partner joins", "Wiadomości działają po dołączeniu partnera"},
    {Text::MissionCoop, "Two motherships together against waves of pirates.", "Dwa statki-bazy razem przeciwko falom piratów."},
    {Text::MissionDuel, "Fleet against fleet. Destroy the other mothership.", "Flota przeciwko flocie. Zniszcz statek-bazę rywala."},
    {Text::MissionCampaign, "Persistent pair campaign with contracts and shared save.", "Wspólna kampania z kontraktami i trwałym zapisem."},
    {Text::MissionChosen, "Chosen", "Wybrana"},
    {Text::BudgetStory, "Credits each player can spend on a fleet. The host decides.", "Kredyty, które każdy gracz może wydać na flotę. Decyduje host."},
    {Text::Mothership, "Mothership", "Statek-baza"},
    {Text::EmptyHint, "Empty slot. Pick a pilot or buy a ship.", "Pusty slot. Wybierz pilota albo kup statek."},
    {Text::AddPilot, "Add pilot", "Dodaj pilota"},
    {Text::RemovePilot, "Remove pilot", "Usuń pilota"},
    {Text::PickPilot, "Pilot for slot", "Pilot na miejsce"},
    {Text::PickCommander, "Mothership commander", "Dowódca statku-bazy"},
    {Text::Commander, "Commander", "Dowódca"},
    {Text::Pilot, "Pilot", "Pilot"},
    {Text::Variant, "Look", "Wygląd"},
    {Text::Hull, "Ship", "Statek"},
    {Text::Turret, "Turret", "Wieżyczka"},
    {Text::System, "System", "System"},
    {Text::BigGun, "Heavy gun", "Duże działo"},
    {Text::SmallGun, "Light gun", "Małe działko"},
    {Text::Rocket, "Missile", "Pocisk"},
    {Text::BigGuns, "Heavy guns", "Duże działa"},
    {Text::SmallGuns, "Light guns", "Małe działka"},
    {Text::Rockets, "Missiles", "Rakiety"},
    {Text::Systems, "Systems", "Systemy"},
    {Text::HullStats, "Shields|Armour|Speed|Agility", "Osłony|Pancerz|Prędkość|Zwrotność"},
    {Text::ShopHint, "Pick an item to buy, or one from the hold below to sell at half price.", "Wybierz towar, który chcesz kupić, albo rzecz z magazynu na dole, żeby ją sprzedać za pół ceny."},
    {Text::NoSlot, "No slot for this", "Brak gniazda"},
    {Text::SquadPaint, "Team colours", "Barwy zespołu"},
    {Text::MixedPaint, "Mixed", "Mieszane"},
    {Text::ChatSoon, "Chat opens here once a partner joins", "Czat otworzy się tutaj, gdy dołączy partner"},
};

static_assert(std::size(kEntries) == static_cast<size_t>(Text::Count));

constexpr bool EntriesFollowTheEnum() {
    for (size_t i = 0; i < std::size(kEntries); ++i) {
        if (kEntries[i].id != static_cast<Text>(i)) return false;
    }
    return true;
}
static_assert(EntriesFollowTheEnum());

constexpr const char* kPolishRoles[][2] = {
    {"Standard Mothership Crew", "Zwykła załoga statku-bazy"},
    {"Systems & Repair Specialist", "Specjalista od systemów i napraw"},
    {"Veteran Capital Commander", "Weteran, dowódca dużych okrętów"},
    {"Elite Tactical Commander", "Elitarny dowódca taktyczny"},
    {"Master Systems & EW Leader", "Mistrz systemów i walki elektronicznej"},
    {"Rookie Pilot", "Początkujący pilot"},
    {"Systems & Gunnery", "Systemy i działa"},
    {"Balanced All-Rounder", "Wszechstronny"},
    {"Systems & Repair", "Systemy i naprawy"},
    {"Sniper / Gunnery", "Snajper, działa"},
    {"Missiles & Salvo", "Rakiety i salwy"},
    {"Shield Polarization", "Polaryzacja osłon"},
    {"Multi-Role Officer", "Oficer uniwersalny"},
    {"Aggressive Dogfighter", "Agresywny, walka z bliska"},
    {"Tactics & Gunnery", "Taktyka i działa"},
    {"Veteran Wing Leader", "Weteran, dowódca skrzydła"},
    {"High-Skill Interceptor", "Doświadczony, myśliwce przechwytujące"},
    {"Elite Tactics Ace", "As, mistrz taktyki"},
    {"EW / Systems Master", "Mistrz walki elektronicznej"},
    {"Top-Tier Interceptor", "Najlepszy w myśliwcach przechwytujących"},
    {"Elite Triada Operative", "Elitarny agent Triady"},
};

constexpr const char* kPaintNames[][2] = {
    {"Star Wolves", "Gwiezdne Wilki"},
    {"Heretic", "Heretyk"},
    {"Triada", "Triada"},
    {"Pirates", "Piraci"},
    {"Patrol", "Patrol"},
    {"Navy", "Flota"},
    {"INOCO", "INOCO"},
    {"USS", "USS"},
    {"Llanowar", "Llanowar"},
};
static_assert(std::size(kPaintNames) == kMaxBaseVariants);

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

std::string PaintName(size_t baseVariant) {
    return baseVariant < std::size(kPaintNames) ? kPaintNames[baseVariant][g_polish ? 1 : 0] : Tr(Text::MixedPaint);
}

std::string PilotRole(const std::string& role) {
    if (!g_polish) return role;
    for (const auto& [english, polish] : kPolishRoles) {
        if (role == english) return polish;
    }
    return role;
}

}
