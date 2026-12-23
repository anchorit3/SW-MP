# StarWolvesMP (`SW-MP`) — Mapa Drogowa Rozwoju (Roadmap)

> **Status dokumentu**: Draft roboczy (żywy plan rozwoju — do doprecyzowywania i aktualizacji po zakończeniu kolejnych kamieni milowych)  
> **Punkt wyjścia**: `v0.3.5` (Protokół v17, Host/Client 2 graczy przez ENet 20 Hz, Windows + Linux/Wine/Proton, Co-op Arena + 1v1, stacja Bastion-7, synchronizacja skrzydeł, dokowania, HUD i auto-updater)  
> **Cel długofalowy**: Pełnoprawna **kooperacja dla trybu fabularnego Star Wolves** (Akty 1–4 + finały) w modelu **dwóch niezależnych flot (2 Statki-Bazy)**, przy zachowaniu spójnego rdzenia MP i zbalansowanej ekonomii kampanii.

---

## Przegląd etapów

| Etap | Wersja docelowa | Główny cel | Kluczowy rezultat |
| --- | --- | --- | --- |
| **Etap 1** | `v0.4.x` | **Rdzeń MP 100% + Integracja UI** *(2 równoległe tory)* | Brakujące rozkazy (portale, patrol), stan bojowy HUD, XP/perki/kapsuły, pełny handel w Bastion-7, podział `MpHooks.cpp` oraz obowiązkowy Pre-Launch Auto-Updater + launcher w menu gry |
| **Etap 2** | `v0.5.0` | **Skrypty fabularne i ekonomia** *(PoC na 1 misji)* | Generyczne NetID zamiast `MP_*`, autorytet Lua na Hoście, replikacja questów/dialogów/cutscenek i ochrona ekonomii dla dwóch flot |
| **Etap 3** | `v0.6.0` | **Pętla kampanii, portale i Save/Load** | Skoki między misjami, osobne hangary/sklepy w `intermission` z podglądem partnera, przycisk **Gotowy do misji** oraz zapis/wczytywanie Co-op |
| **Etap 4** | `v0.7.0` | **Cała kampania (Akty 1–4 + finały)** | Pokrycie wszystkich ~40 misji, w tym scenariuszy specjalnych bez bazy (np. tutorial), oraz opcjonalny balans trudności pod 2 graczy |
| **Etap 5** | `v0.8`–`v1.0` | **Szlif, CI/CD i sieć bez VPN** | Pingi taktyczne, statystyki po meczu, presety flot, GitHub Actions (auto-build & release) oraz opcjonalny NAT punchthrough / relay |

---

## Kluczowe decyzje architektoniczne (zatwierdzone)

1. **Dwie niezależne floty (2 Statki-Bazy)** w trybie fabularnym:
   - Każdy gracz dowodzi własnym Statkiem-Bazą i własnymi myśliwcami.
   - Aby ekonomia i poziom trudności kampanii nie załamały się pod podwójną siłą ognia, nagrody, łupy i asortyment sklepów podlegają ścisłym regułom skalowania/podziału, a fale wrogów są balansowane pod 2 graczy.
2. **Pełny autorytet skryptów Lua po stronie Hosta**:
   - Tylko Host wykonuje logikę fabularną (`triggers.script`, `functions.script`) i spawny NPC.
   - Klient ma zablokowane lokalne triggery fabularne i duplikujące się spawny; otrzymuje od Hosta replikowane zdarzenia, jednostki, zmiany relacji i okna fabularne.
3. **Obowiązkowy Pre-Launch Auto-Updater + Launcher w oknie gry**:
   - Auto-updater uruchamia się **przed startem gry**, automatycznie sprawdza i pobiera aktualizacje (`SW-MP` oraz opcjonalnie `StarWolvesDX11`), a po zakończeniu automatycznie odpala `StarWolves.exe` — bez obecnego ręcznego przycisku wymagającego klikania w lobby.
   - Cała funkcjonalność obecnego zewnętrznego launchera (Host/Join, czat, konfiguracja floty, gotowość) zostaje przeniesiona do menu / nakładki wewnątrz okna gry.
4. **Osobne hangary/sklepy w `intermission` + przycisk gotowości**:
   - Między misjami każdy gracz zarządza własną bazą, hangarem i sklepem z możliwością podglądu floty partnera.
   - Przejście do kolejnej misji nie następuje jednostronnie — wymaga kliknięcia **Gotowy do misji** przez obu graczy.

---

## Etap 1 (`v0.4.x`) — Domknięcie rdzenia MP („MP Core 100%”) + Integracja UI

> Etap podzielony na **dwa niezależne tory**, nad którymi można pracować równolegle przed wejściem w skrypty kampanii.

### Tor A — Rdzeń sieciowy i mechaniki rozgrywki (`Host ↔ Klient`)

- **Brakujące rozkazy i logika taktyczna**
  - [x] **Przelot i wejście do portalu (`CommandComeToPortal`)**: zsynchronizowane przez dopasowanie pozycji 3D portalu (lub `MP_<id>`, jeśli portal ma tag) w `TryExtractOrderSEH` / `ExecuteRemoteOrderSEH` (`OrderType::ComeToPortal`, `kVtblCmdComeToPortal = 0x0064F4BC`).
  - [x] **Patrol okrężny (`RoundPatrol`, adres `0x00546579`)**: zsynchronizowany dwukierunkowo przez `MsgType::RoundPatrolOrder` (`MsgRoundPatrolOrder`, do 16 waypointów, `kVtblCmdRoundPatrol = 0x0064F770`).
  - [x] **Postawy bojowe i role w skrzydle**: zsynchronizowane `btHold` (`CommandStop(0)`) vs `btStop` (`CommandStop(1)`), role w skrzydle (`FlightMember::SetRole` `0x00548110`) oraz przełącznik ognia/rakiet (`WeaponModule::Enable/Disable` `0x005B39F0`/`0x005B3A00`) przez `MsgType::ShipStanceSync`.

- **Stan bojowy na HUD Klienta**
  - [x] **Licznik amunicji rakietowej**: synchronizacja bieżącej liczby rakiet (`RocketModule + 0x7A0`) dla myśliwców i baz przez `MsgType::ShipCombatHudSync`.
  - [x] **Realne ładunki i cooldowny zdolności specjalnych**: autorytatywna synchronizacja `+0xC0 charges` oraz `+0xCC cooldown` z Hosta co 250 ms (i natychmiast po rzuceniu specjala / odpaleniu rakiety) przez `MsgType::ShipCombatHudSync`.

- **Progres pilotów i przeżywalność**
  - [x] **XP, awanse i perki pilotów**: synchronizacja zdobywanego doświadczenia (`MsgType::PilotXpSync`, Host -> Klient co 500 ms z deltą >= 0.5) oraz wyborów perków pasywnych i aktywnych (`MsgType::PilotPerkSync`, dwukierunkowo przez `FleetTransfer::GrantShipPilotPerk`).
  - [x] **Kapsuły ratunkowe**: zsynchronizowane przez `EscapePodHooks` (katapultowanie, 30s ochrony, podjęcie przez bazę partnera i trwała śmierć przy zniszczeniu; zweryfikowane w `test_step4_defeat.ps1`).

- **Pełny hangar i handel w misji (Bastion-7)**
  - [ ] **Zakup i wymiana kadłubów myśliwców**: rozszerzenie `ShipLoadoutSync` (dziś synchronizuje tylko zamontowane moduły w `MpHooks::ApplyRemoteShipModules`) o zmianę samego statku/kadłuba, kupno nowego myśliwca i przeniesienie pilota w trakcie misji.
  - [ ] **Spójność ładowni bazy, asortymentu stacji i kredytów**: synchronizacja budżetu/kredytów podczas kupna i sprzedaży w Bastion-7 oraz wspólnych/skalowanych zapasów stacji.

- **Higiena kodu, stabilność i sieć**
  - [ ] **Refaktor `src/hooks/MpHooks.cpp`**: podział ~4400-liniowego monolitu na czytelne moduły (`HooksEntity`, `HooksFlight`, `HooksDock`, `HooksCombat`, `HooksUI`, `HooksArena`) ułatwiający pracę wielu programistom bez konfliktów przy merge'u.
  - [ ] **Porządek w kodzie**: usunięcie nieużywanych legacy okien Win32 w `src/ui/` (`LobbyWindow`, `HangarWindow`) lub jasne wydzielenie i weryfikacja wywołań takich jak `kAddrFlightSetFormation` (`0x00550010` — dziś ten adres jest współdzielony z `IsVisibleForSide`).
  - [ ] **Płynniejsza interpolacja ruchu (20 Hz)**: wygładzanie pozycji/orientacji w `ApplyShipTransformAndHpSEH` zamiast twardego nadpisywania z pakietu na pakiet (redukcja mikroszarpania przy wyższym pingu przez VPN).
  - [ ] **Czat w trakcie misji + czyste rozłączanie**: prosta obsługa czatu w grze (`MsgType::Chat` działa już w protokole) oraz odporne zachowanie przy utracie połączenia lub wyjściu partnera do lobby.

### Tor B — Niezależny tor (2. deweloper): Pre-Launch Auto-Updater + Launcher w menu gry

- **Obowiązkowy Pre-Launch Auto-Updater**
  - [ ] Wydzielenie lub przebudowa lekkiego startowego bootstappera, który **uruchamia się przed grą**, automatycznie sprawdza najnowszą wersję `SW-MP` (i opcjonalnie `StarWolvesDX11`), pobiera/instaluje aktualizację bez pytania o kliknięcie opcjonalnego przycisku, a gdy wszystko jest aktualne — **automatycznie uruchamia grę**.
- **Launcher w oknie gry (`StarWolves.exe`)**
  - [ ] Przeniesienie funkcjonalności obecnego launchera (Host / Join, lobby, czat, wybór trybu/budżetu, konfiguracja baz i skrzydeł, gotowość, status wersji partnera) bezpośrednio do menu / nakładki wewnątrz okna gry.
  - [ ] Zachowanie pełnej zgodności na **Windows** (D3D9 oraz wrapper **DX12+DXR**) oraz **Linux / Wine / Proton** (bez regresji fokusu myszy i bez konieczności ręcznego alt-tabowania do osobnego okna przeglądarki).

---

## Etap 2 (`v0.5.0`) — Skrypty fabularne i ekonomia dla 2 flot *(PoC na 1 misji)*

> **Cel sprawdzający**: przejście od początku do końca jednej wybranej misji fabularnej (`level_0_01` / `level_1_01`) przez dwóch graczy bez desynchronizacji i duplikatów.

- **Generyczne NetID dla całego świata gry**
  - [ ] Zastąpienie twardego filtrowania nazw `MP_<id>` uniwersalną tabelą NetID przydzielaną przez Hosta wszystkim obiektom ze skryptów misji (statkom gracza, eskorcie, piratom, stacjom, portalom, kontenerom i wrakom).
  - [ ] Zbudowanie mechanizmu spawnowania i wiązania dynamicznych obiektów u Klienta na podstawie komunikatów Hosta.

- **Autorytet skryptów Lua po stronie Hosta**
  - [ ] Blokada wykonywania `triggers.script`, `functions.script` i skryptowych spawnów po stronie Klienta.
  - [ ] Replikacja kluczowych zdarzeń kampanii z Hosta do Klienta:
    - dynamiczny spawn/despawn statków i fal wrogów,
    - zmiany relacji zespołów i grup (`SetInitTeamRelation`, `SetGroupRelation`),
    - cele i aktualizacje questów (`AddQuest`, `SetQuestState`),
    - komunikaty radiowe (`Pilot:Message`),
    - okna wyborów fabularnych (`Dialog_*.xml`) z kontrolą, kto i kiedy podejmuje decyzję,
    - cutscenki skryptowe (`movie.script` — synchronizacja kamery/pauzy/przejścia lub bezpieczne pominięcie dla spójności stanu).

- **Zabezpieczenie ekonomii dla dwóch niezależnych flot**
  - [ ] Jedno źródło prawdy na Hoście dla nagród za misje i łupów z przestrzeni (brak dublowania kredytów/modułów przy wspólnym niszczeniu wrogów).
  - [ ] Zasady podziału budżetu/nagród między Graczem 1 i Graczem 2 oraz limity unikalnego wyposażenia.
  - [ ] Wstępne skalowanie siły lub liczebności przeciwników pod dwie aktywne bazy i dwa zespoły myśliwców.

---

## Etap 3 (`v0.6.0`) — Pętla kampanii (`intermission`), portale i Save/Load Co-op

- **Przejścia przez portale między misjami**
  - [ ] Synchronizacja wejścia przez portal wyjściowy misji, ekranu ładowania kolejnego poziomu (`StartLevel`) i poprawnej inicjalizacji obu flot po skoku.

- **Wspólna faza między misjami (`intermission`)**
  - [ ] **Osobne hangary i sklepy**: każdy z graczy ma dostęp do własnego Statku-Bazy, hangaru i własnego budżetu/zakupów, bez wzajemnego nadpisywania zmian.
  - [ ] **Podgląd partnera**: zakładka lub widok podglądu floty, ekwipunku i gotowości drugiego gracza.
  - [ ] **Mechanika gotowości (Ready Check)**: zablokowanie jednostronnego uruchomienia kolejnej misji / wyboru kontraktu — przejście do przestrzeni następuje dopiero po kliknięciu **Gotowy do misji** przez obu graczy (podobnie przy akceptacji zlecenia na mapie galaktyki).

- **Zapisywanie i wczytywanie kampanii Co-op**
  - [ ] Rozszerzenie natywnego zapisu Hosta o plik towarzyszący ze stanem MP (identyfikatory NetID, flota/hangar/ładownia/kredyty/perki Gracza 2).
  - [ ] Synchronizacja wczytania zapisu z Hosta do Klienta w lobby/menu gry.

---

## Etap 4 (`v0.7.0`) — Pełne pokrycie kampanii (Akty 1–4 + finały) i balans

- **Przegląd i testy ponad 40 misji kampanii (`level_0_01` .. `level_4_06`, `final_1`, `final_2`)**
  - [ ] Obsługa misji specjalnych **bez własnego Statku-Bazy** (np. samouczek / początek gry i wybrane zadania specjalne, gdzie gracze operują wyłącznie myśliwcami lub jednostkami tymczasowymi — przydział myśliwców między Graczem 1 i Graczem 2).
  - [ ] Obsługa nietypowych konstrukcji fabularnych: tymczasowi piloci/sojusznicy dołączający w locie, misje skradankowe, wielokrotne przejęcia kontroli nad obiektami, wieloetapowe sekwencje dialogowe i rozwidlenia finałowe.
- **Balans trudności Co-op**
  - [ ] Opcjonalny mnożnik trudności / skalowania wrogich eskadr dla zachowania wyzwania przy dwóch Statkach-Bazach.

---

## Etap 5 (`v0.8`–`v1.0`) — Szlif UX, automatyzacja CI/CD i sieć bez VPN

- **UX w grze i lobby**
  - [ ] Pingi / znaczniki taktyczne na mapie i w przestrzeni 3D wysyłane do partnera.
  - [ ] Podsumowanie po misji (zestrzelenia, zadane obrażenia, zdobyte kredyty/łupy obu graczy).
  - [ ] Zapisywanie i wczytywanie własnych presetów flot w lobby / trybie potyczki.
- **Automatyzacja wydań (CI/CD)**
  - [ ] Pipeline **GitHub Actions** budujący automatycznie wersje Windows (MSVC x86) i Linux (MinGW-w64), uruchamiający testy smoke i tworzący gotowe paczki GitHub Release po wypchnięciu taga `vX.Y.Z`.
- **Łączność bez wymaganego VPN**
  - [ ] Opcjonalny mechanizm NAT punchthrough / lekki serwer pośredniczący (relay) lub lobby kodowe, żeby gracze mogli łączyć się bez ręcznej konfiguracji Radmin VPN / ZeroTier.

---

## Zasady pracy nad roadmapą

1. **Jedno wydanie = jeden spójny zakres**: dla każdej wersji wybieramy zamknięty zestaw zadań z bieżącego etapu i nie wrzucamy niepowiązanych zmian w trakcie prac.
2. **Bezpieczeństwo regresji**: przed każdym tagiem wykonujemy build + automatyczne testy smoke + realną sesję testową przez VPN (Windows oraz Linux/Wine/Proton).
3. **Dokumentacja na bieżąco**: po domknięciu każdego kamienia milowego odhaczamy zadania w tym pliku i dopisujemy nowe odkrycia adresów silnika do [RE_MAP.md](RE_MAP.md) oraz [AI_KNOWLEDGE_BASE.md](AI_KNOWLEDGE_BASE.md).
