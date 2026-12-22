# Co-op: własna kampania kontraktowa dla dwóch baz

> **Status**: propozycja do dyskusji. Uzupełnia [ROADMAP.md](ROADMAP.md): Etap 1 pozostaje wspólnym fundamentem, a dla Etapów 2–4 proponuje inną drogę. Sama roadmapa nie jest w tym PR zmieniana.

## Czego chcemy od co-opa

**Mam swój statek-bazę, swoich pilotów i swój rozwój, i gram nimi w jednej, wspólnej kampanii we dwóch.**

## Propozycja w skrócie

Zamiast przerabiać oryginalną kampanię na dwóch graczy, robimy własną, od początku pisaną pod dwie bazy. Dwóch najemników, każdy ze swoim statkiem-bazą i swoim skrzydłem, bierze razem kontrakty.

## Dlaczego nie oryginalna kampania

Oryginał jest napisany o jednej drużynie z jedną bazą. Ze skryptów w `Data.dat`:

- 175 linii `SetObject(s)` jest przypiętych do zmiennej `mothership`, w 41 z 43 misji. Triggery nie zobaczą bazy drugiego gracza.
- 27 misji wykonuje logikę w trakcie cutscenek przez `AddScriptKey` (np. `ship_Pat_betray:Delete()` w `level_1_06`), więc pominięcie filmu może zmienić stan misji.
- 374 odpowiedzi w dialogach mają niepusty `<lua_function>`, czyli wybór w dialogu wykonuje kod misji.
- W 12 misjach działają losowe spotkania oparte na `RAND`.

Dałoby się to przerobić, ale drugi gracz nadal byłby gościem w cudzej historii, a do „mojej bazy i mojego rozwoju” ta fabuła nie jest potrzebna.

## Pętla gry

1. **Lobby.** Po sparowaniu graczy wczytujemy wspólną kampanię albo zaczynamy nową.
2. **Port.** Każdy zarządza swoim statkiem-bazą i skrzydłem. Hangar jak w oryginale, stocznia, czarny rynek do odblokowania (odblokowywany perkiem pilota), najemnicy do wynajęcia. Można podejrzeć bazę i najemników partnera.
3. **Kontrakt.** Przychodzi mailem, jak w oryginale, do naszej własnej skrzynki kontraktów w UI Portu:
   - z instrukcją misji z góry, albo
   - z instrukcją spotkania na żywo, na którym padają kolejne wytyczne (natywne komunikaty radiowe z Lua: `Pilot:Message` + `AddQuest`).
4. **Misja.** 20–40 minut, razem, ze wspólną aktywną pauzą. Bazy zbierają łup do swoich ładowni.
5. **Intermission.** Podział i wymiana łupu między flotami, rozwój, zapis.

## Najemnicy

Bohaterowie są nasi, nie z oryginalnej kampanii. Musi istnieć **rekrutacja zapasowych najemników**, żeby po kilku porażkach pula pilotów się nie wyczerpała.

Propozycja, do potwierdzenia:

- 15–20 przygotowanych najemników, z nazwiskiem, portretem, charakterem i ceną.
- Do tego losowo generowani rekruci, tani i bez perków, dostępni zawsze.
- Pula przygotowanych jest wspólna: najemnik zatrudniony przez jednego gracza jest niedostępny dla drugiego.

## Ekonomia

Kierunek: łup zbierany w przestrzeni trafia do ładowni bazy, która go zebrała, a podział i wymiana odbywają się w Intermission. Wspólne decydowanie, w co inwestujemy, ma być częścią strategii i pozwalać na podział ról (jeden zbiera, drugi broni albo atakuje).

Propozycja szczegółów, do potwierdzenia:

- Kredyty za kontrakt dzielone automatycznie po połowie.
- Zebrany łup trafia po misji na wspólny stół: wybieramy na zmianę albo się wymieniamy. Dzięki temu gracz, który bronił, nie zostaje z niczym.
- Opcjonalny wspólny fundusz na duże zakupy.
- Opcja „pożycz”: moduł partnera na jedną misję.

### Czarny rynek

- Odblokowywany jak w oryginale — przez umiejętność (**perk**) pilota (np. u Korsarza / Ace'a).
- Zakładka Czarnego Rynku w Porcie otwiera się tylko wtedy, gdy gracz ma w składzie żywego najemnika „z kontaktami” (z odblokowanym tym perkiem).
- Jeśli takiego pilota ma tylko jeden gracz, może kupować sprzęt również dla partnera (wymiana w Intermission).
- Śmierć tego pilota w kapsule odcina dostęp do Czarnego Rynku do czasu wyszkolenia albo zrekrutowania następcy — daje to realny powód, by go osłaniać w walce.

## Magazyn portowy i ładownia bazy

- **Magazyn portowy** jest bezpieczny. Porażka go nie dotyka.
- **Ładownia bazy** to to, co zabrałeś na misję albo zebrałeś w locie. Tym ryzykujesz: przy zniszczeniu bazy przepada. Co brać na pokład, jest decyzją taktyczną.

## Śmierć pilota i kapsuły

- Po zniszczeniu myśliwca pilot jest w kapsule. **Ginie na stałe tylko wtedy, gdy nikt jej nie podejmie.** Podjąć może także baza partnera.
- **Wygrana misja**: wszystkie kapsuły, które jeszcze dryfują, liczą się jako uratowane.
- **Przegrana lub ucieczka**: niepodjęte kapsuły przepadają razem z pilotami. Odwrót ma być decyzją: uciekam teraz albo wracam po pilota pod ostrzał.
- **Wrogowie mogą zniszczyć kapsułę**, ale dopiero po czasie ochronnym (na start ok. 30 s, do strojenia).

Pomysł, jeszcze nieustalony: pilot podjęty przez bazę partnera jest u partnera na pokładzie. Żeby go odzyskać, trzeba się spotkać, albo partner może zażądać okupu.

## Utrata statku-bazy i porażka

Zniszczenie **którejkolwiek** bazy oznacza przegrany kontrakt. Nie cofamy się do stanu sprzed misji, tylko wracamy do portu i się odbudowujemy:

| | Skutek |
| --- | --- |
| Zniszczona baza | wraca odholowana, płacimy za odbudowę, zawartość jej **ładowni** przepada |
| Magazyn portowy obu graczy | bezpieczny |
| Druga baza | wraca tak, jak stała |
| Piloci w całych myśliwcach | żyją |
| Piloci w niepodjętych kapsułach | giną |
| Łup z tej misji | przepada |
| Kontrakt | spalony, bez wypłaty |

**Koszt odbudowy bazy** jest procentowy i skaluje się z postępem kampanii: ok. **20–25% wartości bazowej kadłuba + ok. 15% wartości zamontowanych systemów** (docelowo równowartość ok. **1–1,5 średniego kontraktu** na aktualnym etapie; dokładne wartości do strojenia w balansie). Dzięki temu na początku nie zabija ekonomii, a w późniejszym etapie utrata cięższej bazy nadal boli i naturalnie uruchamia mechanikę długu u Gwiezdnych Wilków.

Zabezpieczenia przed spiralą śmierci:

- Odbudowa bazy jest zawsze możliwa, choćby na kredyt u Gwiezdnych Wilków. Dług spłaca się jednym narzuconym, trudniejszym kontraktem bez wypłaty (albo z symbolicznym zwrotem za amunicję), który zeruje go w całości.
- Zawsze dostępny jest jeden łatwy, słabo płatny kontrakt, na którym można stanąć na nogi.

Kampania nigdy nie kończy się automatycznie. **Trybu hardcore nie ma.**

## Zapis

- Multiplayer ma **osobny system save'ów**, niezależny od natywnego.
- **Save należy do pary graczy.** Zawiera obie bazy, pilotów, magazyny portowe, ładownie, fundusze, stan puli najemników i odblokowania. Z innym partnerem zaczyna się nową kampanię. Nie ma profilu gracza przenoszonego między kampaniami.
- **Gramy tylko razem.** Bez partnera kampania czeka.
- Zapis automatyczny, tylko w porcie. Nie serializujemy trwającej misji.
- Kopia save'a jest u obu graczy, każdy może hostować. Save ma numer rewizji. Przy połączeniu lobby automatycznie synchronizuje nowszą rewizję, z ostrzeżeniem. Jeśli **obie** kopie zmieniły się od ostatniej wspólnej rewizji, lobby pyta, którą wziąć.
- **Śmierć pilota zapisuje się natychmiast**, w momencie zniszczenia jego kapsuły. Samo zestrzelenie myśliwca niczego nie zapisuje: pilot, który dryfował w kapsule w chwili crasha, przy powtórce kontraktu żyje.
- **Crash albo zerwane łącze**: kontrakt można powtórzyć. Piloci, których kapsuły już zniszczono, zostają martwi, ale ich myśliwce i moduły wracają z zapisu w porcie.
- **Świadoma ucieczka** to normalna przegrana.

## Aktywna pauza

Obaj gracze mogą pauzować i wznawiać. Na ekranie widać, kto przełączył. Krótki cooldown (ok. 0,5 s) chroni przed przypadkowym jednoczesnym naciśnięciem Spacji.

## Fabuła

Po pierwszej grywalnej wersji, jako łańcuchy kontraktów.

- **Gwiezdne Wilki jako legendarni patroni.** Pojawiają się epizodycznie, z trudnymi kontraktami. Gracze zachowują pełną autonomię.
- Do rozważenia: **Prekursorzy i opóźnione konsekwencje aktywacji Gwiezdnego Młota** jako źródło nowych, groźnych wyzwań.

## Technika

- **Silnik: Star Wolves 1.** Mamy do niego RE, hooki i sieć, a dwie bazy, fale piratów, loot, dokowanie i stacja handlowa działają już w `mp_arena`. SW2 i SW3 to inne pliki wykonywalne, czyli adresy i hooki od zera.
- **Misje piszemy sami**, jako luźne poziomy w `DATA\Scripts\` (tak jak `mp_arena`). Logika misji działa na hoście i od początku wie o dwóch graczach.

## Kolejność prac

**Fundament: Etap 1 z [ROADMAP.md](ROADMAP.md).** Domknięcie braków sieciowych, portale (`CommandComeToPortal`), synchronizacja HUD rakiet i specjali, refaktor `MpHooks.cpp`. Jest potrzebny niezależnie od kierunku fabularnego. Refaktor najlepiej na początku, a reszta może iść równolegle ze spike'ami poniżej.

Część kampanijna, od największego ryzyka:

1. **Spike: czy umiemy wyjąć flotę z gry i włożyć ją z powrotem.** Single player wystarczy: zdobądź XP i perk, zapisz flotę do pliku, wczytaj na innej mapie, sprawdź, że pilot jest ten sam. Bez tego nie ma „mojego rozwoju”.
2. **Spike: kapsuły.** Znaleźć w silniku moment katapultowania, podjęcia i zniszczenia kapsuły, sprawdzić, czy da się związać kapsułę z pilotem i zsynchronizować ją po sieci.
3. **Pierwsza grywalna wersja.** Dwa kontrakty. Gramy pierwszy, wyłączamy komputery, następnego dnia gramy drugi i pilot ma perk z wczoraj. Bez mapy galaktyki, fabuły i balansu.
4. **Reguły kapsuł, utraty bazy i porażki** z sekcji wyżej.
5. **Dopiero potem** maile i spotkania, pełna pula najemników, czarny rynek, ekonomia z porządnym UI, balans, fabuła.
