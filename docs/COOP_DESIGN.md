# Co-op: własna kampania kontraktowa dla dwóch baz

> **Status**: propozycja do dyskusji. Uzupełnia [ROADMAP.md](ROADMAP.md) i proponuje inną drogę dla Etapów 2–4. Sama roadmapa nie jest w tym PR zmieniana.

## Czego chcemy od co-opa

**Mam swój statek-bazę, swoich pilotów i swój rozwój, i gram nimi razem z kumplem.**

## Propozycja w skrócie

Zamiast przerabiać oryginalną kampanię na dwóch graczy, robimy własną, od początku pisaną pod dwie bazy. Dwóch najemników, każdy ze swoją firmą, bierze razem kontrakty.

## Dlaczego nie oryginalna kampania

Oryginał jest napisany o jednej drużynie z jedną bazą. Ze skryptów w `Data.dat`:

- 175 linii `SetObject(s)` jest przypiętych do zmiennej `mothership`, w 41 z 43 misji. Triggery nie zobaczą bazy drugiego gracza.
- 27 misji wykonuje logikę w trakcie cutscenek przez `AddScriptKey` (np. `ship_Pat_betray:Delete()` w `level_1_06`), więc pominięcie filmu może zmienić stan misji.
- 374 odpowiedzi w dialogach mają niepusty `<lua_function>`, czyli wybór w dialogu wykonuje kod misji.
- W 12 misjach działają losowe spotkania oparte na `RAND`.

Dałoby się to przerobić, ale drugi gracz nadal byłby gościem w cudzej historii, a do „mojej bazy i mojego rozwoju” ta fabuła nie jest potrzebna.

## Pętla gry

1. **Port.** Każdy zarządza swoim: baza, piloci, perki, sprzęt, kasa.
2. **Wybór kontraktu.** Eskorta, napad na konwój, obrona stacji, polowanie na asa piratów.
3. **Misja.** 20–40 minut, razem, ze wspólną aktywną pauzą.
4. **Podział łupu.** Kto bierze który moduł.
5. **Powrót.** Postęp się zapisuje, odblokowują się trudniejsze kontrakty.

Fabuła może przyjść później, jako łańcuchy kontraktów.

## Śmierć pilota i kapsuły

Ustalone:

- Po zniszczeniu myśliwca pilot jest w kapsule. **Ginie na stałe tylko wtedy, gdy nikt jej nie podejmie.** Podjąć może także baza partnera.
- **Wygrana misja**: wszystkie kapsuły, które jeszcze dryfują, liczą się jako uratowane.
- **Przegrana lub ucieczka**: niepodjęte kapsuły przepadają razem z pilotami. Odwrót ma być decyzją: uciekam teraz albo wracam po pilota pod ostrzał.
- **Wrogowie mogą zniszczyć kapsułę**, ale dopiero po czasie ochronnym (na start ok. 30 s, do strojenia).

Pomysł, jeszcze nieustalony:

- Pilot podjęty przez bazę partnera jest u partnera na pokładzie. Żeby go odzyskać, trzeba się spotkać, albo partner może zażądać okupu.

## Technika

- **Silnik: Star Wolves 1.** Mamy do niego RE, hooki i sieć, a dwie bazy, fale piratów, loot, dokowanie i stacja handlowa działają już w `mp_arena`. SW2 i SW3 to inne pliki wykonywalne, czyli adresy i hooki od zera.
- **Misje piszemy sami**, jako luźne poziomy w `DATA\Scripts\` (tak jak `mp_arena`). Logika misji działa na hoście i od początku wie o dwóch graczach.
- **Postęp żyje w naszym profilu gracza**, poza natywnym save'em gry.

## Kolejność prac: najpierw ryzyko

1. **Spike: czy umiemy wyjąć flotę z gry i włożyć ją z powrotem.** Single player wystarczy: zdobądź XP i perk, zapisz flotę do pliku, wczytaj na innej mapie, sprawdź, że pilot jest ten sam. Bez tego nie ma „mojego rozwoju”, więc to idzie przed wszystkim innym.
2. **Spike: kapsuły.** Znaleźć w silniku moment katapultowania, podjęcia i zniszczenia kapsuły, sprawdzić, czy da się związać kapsułę z pilotem i zsynchronizować ją po sieci.
3. **Pierwsza grywalna wersja.** Dwa kontrakty. Gramy pierwszy, wyłączamy komputery, następnego dnia gramy drugi i pilot ma perk z wczoraj. Bez mapy galaktyki, fabuły i balansu.
4. **Reguły kapsuł** z sekcji wyżej.
5. **Dopiero potem** więcej kontraktów, podział łupu z porządnym UI, balans, łańcuchy fabularne.

## Otwarte pytania

- Gdzie leży profil: każdy trzyma swój lokalnie, czy host trzyma oba? Co z oszukiwaniem i czy nas to w ogóle obchodzi?
- Co przy zniszczeniu statku-bazy?
- Co przy rozłączeniu albo crashu w połowie misji: powtórka kontraktu czy liczy się jako przegrana?
- Kto może włączyć i wyłączyć aktywną pauzę?
- Jak dzielimy łup, gdy obaj chcą to samo?
- Czy można grać swoją firmą solo albo z innym partnerem?
