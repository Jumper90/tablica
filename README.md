# Tablica odjazdów: program

Pokazuje najbliższe odjazdy z wybranego przystanku na płytce **ESP32-2432S028R** (2,8 cala, z USB-C).
Domyślny przystanek to **Rżąka**. Wygląda jak stara tablica z klapkami: litery przerzucają się, gdy odjazd się zmienia.

Działa w dwóch krokach. GitHub co 3 godziny robi z rozkładów ZTP mały plik dla każdego Twojego przystanku.
Tablica pobiera jeden z nich, a co 30 sekund bezpośrednio z ZTP prognozy na żywo.

Obsługa na co dzień: `INSTRUKCJA-OBSLUGI.pdf`. Kopia na drugim koncie: `KOPIA-ZAPASOWA.md`. Obudowa do druku 3D: `obudowa`.

## Uruchomienie

### 1. Rozkład na GitHubie (darmowe konto)
Masz już repozytorium od tablicy LED? Pomiń ten krok. Format plików jest ten sam i jedno repozytorium obsłuży obie tablice.

1. Załóż **publiczne** repozytorium, np. `tablica`, z gałęzią `main`.
2. Wejdź w **Settings → Pages** i w polu *Source* wybierz **GitHub Actions**.
3. Wgraj całą zawartość tego folderu (*Add file → Upload files*), razem z folderem `.github`.
   Jeśli `.github` się nie wgra, utwórz na stronie plik `.github/workflows/rozklad.yml` i wklej jego treść.
4. W zakładce **Actions** wybierz *Rozklad dla tablicy → Run workflow* i poczekaj na zielony znaczek.
5. Otwórz `https://TWOJ-LOGIN.github.io/tablica/odjazdy.txt`. Mają tam być linie i godziny z Twojego przystanku.

### 2. Program na płytkę
Podłącz płytkę kablem **USB-A – USB-C** do przesyłu danych. Kabel C–C na tej płytce często nie działa.

- **Bez instalowania:** w Chrome albo Edge otwórz https://espressif.github.io/esptool-js/, kliknij *Connect*,
  wybierz port, wskaż plik `program/gotowe/tablica-mpk.bin`, wpisz adres `0x0` i kliknij *Program*.
- **Z kodu:** otwórz folder `program` w VS Code z rozszerzeniem PlatformIO i kliknij *Upload*.

Gdy komputer nie widzi portu, zainstaluj sterownik CH340. Gdy wgrywanie nie rusza, przytrzymaj BOOT na płytce.

### 3. Ustawienia z telefonu
1. Tablica pokaże kod QR i hasło do sieci `Tablica-MPK`. Połącz z nią telefon.
2. Wybierz domowe Wi-Fi (2,4 GHz), wpisz hasło i wklej adres `https://TWOJ-LOGIN.github.io/tablica/`.
   Adres z `odjazdy.txt` na końcu też działa. Zapisz. Pokaże się pierwszy przystanek z listy.
3. Inny przystanek? Po około 2 minutach działania otwórz ustawienia jeszcze raz (palec na ekranie przez 4 s), wpisz kilka liter nazwy i wybierz przystanek albo jeden słupek.

Później ustawienia otwiera **przytrzymanie ekranu przez 4 sekundy**. Puste pole Wi-Fi zostawia obecną sieć.

## Przystanek, linia, kierunek
W ustawieniach na telefonie wybierzesz dowolny przystanek z rozkładów ZTP, cały albo jeden słupek. Listę tablica pobiera raz na dobę.
Przystanek domyślny i własne zestawy z filtrami ustawia się w repozytorium:

Zmień listę `przystanki` w `rozklad/config.json` w repozytorium. Pliki przeliczą się same.

```json
"przystanki": [
  { "przystanek": "Rżąka" },
  { "przystanek": "Bieżanowska", "linie": ["144"], "kierunki": ["Prądnik"] }
]
```

- Pierwszy przystanek jest domyślny. Inny wybierasz w ustawieniach na telefonie.
- Nazwa musi być cała, ale wielkość liter i polskie znaki nie mają znaczenia (`rzaka` też działa).
- `kierunki` to fragment nazwy kierunku. Linie i kierunki możesz też zawęzić w ustawieniach na telefonie.
- `stop_ids` wybiera jeden słupek, np. `"A:13704"`. Ma pierwszeństwo przed nazwą. Numer może się zmienić
  z nowym rozkładem, więc bezpieczniej wybierać kierunkiem.
- Listę przystanków, słupków i kierunków pokaże `python rozklad/zbuduj_rozklad.py --szukaj rzaka`
  (na Windows najpierw `pip install tzdata`).

Przyjazdy na końcowy przystanek są pomijane, bo nimi nie odjedziesz.

## Co widać na ekranie
Trzy najbliższe odjazdy. Dla każdego: linia i czas, a pod nimi na całą szerokość kierunek, czyli dokąd jedzie.

- **7 min**, zielona kropka i „na żywo”: prognoza z ZTP. Pod spodem odchylenie od rozkładu albo „o czasie”.
- **~7 min** i „z rozkładu”: falka oznacza, że dla tego kursu nie ma teraz danych na żywo. Obok godzina z rozkładu.
- **Odwoł.** albo **Omija** na czerwonych klapkach: kurs odwołany albo nie zatrzyma się tutaj.
- **Biały pasek z wykrzyknikiem** u góry: brak Wi-Fi, brak danych na żywo albo stary rozkład. Bez sieci tablica dalej
  pokazuje rozkład do końca pobranego pliku.

**Krótkie dotknięcie** pokazuje następne odjazdy (4-6, potem 7-9). Po 15 sekundach tablica sama wraca do pierwszych.
W nocy pierwsze dotknięcie tylko rozjaśnia ekran na 30 sekund.

Co minutę przerzucają się tylko cyfry, które się zmieniły. Cała tablica przerzuca się, gdy autobus odjedzie.
Wolisz spokojny ekran z 5 odjazdami? W ustawieniach wpisz `0` w polu *Wygląd*.

### Długie nazwy
Kierunek ma 16 klapek. Dłuższą nazwę program skraca sam. Własny skrót (do 16 znaków) dopisz w `skroty` w `rozklad/config.json`.

## Gdy coś nie gra
- **Czarny albo krzywy ekran:** naciskaj krótko BOOT na płytce, aż obraz będzie prosty. Program ma 6 sterowników dla różnych partii wyświetlacza i zapamięta wybór. Numer widać w ustawieniach.
- **Kolory jak na negatywie, obraz do góry nogami:** przełączniki w ustawieniach.
- **Ściemnianie czujnikiem:** przytrzymaj ekran 1-3 sekundy, u góry zobaczysz odczyt (w wyglądzie zwykłym na dole). Sprawdź go w dzień i w nocy, a w ustawieniach
  wpisz próg pośrodku. Zero oznacza ściemnianie według godzin.
- **Tylko dane z rozkładu:** podgląd portu szeregowego (115200) pokaże dla każdej grupy liczbę kursów i trafień.
  Zero trafień przy wielu kursach oznacza, że identyfikatory w rozkładzie i na żywo się rozjechały. Uruchom *Run workflow*.
- **„! Stary rozkład”:** zajrzyj do *Actions*. GitHub wyłącza harmonogram po 60 dniach bez zmian
  w repozytorium. Skrypt próbuje temu zapobiec, ale jeśli się nie uda, włącz go tam ręcznie.

## Ograniczenia
- Prognozy są tak dobre, jak dane ZTP. Na pętli, zanim autobus ruszy, często będzie tylko rozkład.
- Gdy ZTP poda prognozę dla wcześniejszych przystanków, ale nie dla naszego, opóźnienie przenosimy tylko wtedy,
  gdy jest podane jako opóźnienie. Sama godzina nie wystarczy i zostaje rozkład.
- Tablica sprawdza certyfikaty HTTPS listą urzędów Mozilli. Lista się starzeje, więc raz na rok lub dwa uruchom
  `narzedzia/zrob_certyfikaty.py` i wgraj program od nowa.

## Testy
`testy/uruchom.sh` (Linux) sprawdza skrypt i odczyt danych na sztucznych plikach. Z `LOVYANGFX=katalog_biblioteki` sprawdza też klapki.
`testy/podglad.cpp` i `testy/podglad.py` rysują ekran na PC tym samym kodem. Litery na klapki robi `narzedzia/zrob_klapki.py`.

Dane: ZTP w Krakowie, www.ztp.krakow.pl, CC BY 4.0, przetworzone (wybrany przystanek, przeliczone czasy).
Czcionki: Roboto (SIL OFL 1.1), DejaVu Sans. Biblioteki: LovyanGFX, WiFiManager.
