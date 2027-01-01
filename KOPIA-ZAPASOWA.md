# Kopia zapasowa na drugim koncie

Tablice biorą rozkład z plików, które to repozytorium samo przelicza z danych ZTP Kraków.
Kopia na innym koncie robi to samo niezależnie. Gdy główne źródło padnie, tablice przejdą na kopię same,
jeśli mają wpisany **zapasowy adres** (punkt C).

Wystarczy jedno z dwojga: A albo B. GitLab (B) chroni też przed awarią całego GitHuba.

## A. Drugie konto na GitHubie
1. Załóż darmowe konto na https://github.com i utwórz **publiczne** repozytorium `tablica`, puste.
2. Wejdź w **Settings → Pages** i w polu *Source* wybierz **GitHub Actions**.
3. Kliknij **Add file → Upload files** i przeciągnij **zawartość** tego folderu, razem z `.github`. Zapisz: **Commit changes**.
   Nie widać `.github`? W Windows włącz *Widok → Pokaż → Ukryte elementy*. Inny sposób: **Add file → Create new file**,
   nazwa `.github/workflows/rozklad.yml`, wklej treść tego pliku.
4. Zakładka **Actions**: jeśli jest przycisk włączający, kliknij go. Potem *Rozklad dla tablicy → Run workflow*.
5. Po zielonym znaczku otwórz `https://LOGIN.github.io/tablica/odjazdy.txt`. Mają tam być godziny i linie.

Adres do tablicy: `https://LOGIN.github.io/tablica/`

Zamiast punktów 1-3 można zrobić **Fork** istniejącego repozytorium. Ustawienie z punktu 2 i punkt 4 są wtedy tak samo potrzebne.

## B. Konto na GitLabie
1. Załóż darmowe konto na https://gitlab.com. GitLab może poprosić o potwierdzenie tożsamości, zanim uruchomi zadania.
2. **New project → Import project → Repository by URL** i podaj adres głównego repozytorium (`https://github.com/Jumper90/tablica.git`).
   Gdy go już nie ma: **Create blank project** i wgraj zawartość tego folderu. Ważny jest plik `.gitlab-ci.yml`.
   Projekt ustaw jako **publiczny**.
3. **Build → Pipelines → New pipeline**, uruchom i poczekaj na zielony znaczek.
4. **Build → Pipeline schedules → New schedule**: wzór `23 */6 * * *`, strefa Warsaw. To odświeżanie co 6 godzin.
   Częściej nie warto, bo darmowe konto ma miesięczny limit minut.
5. **Deploy → Pages** pokaże adres strony. Dopisz do niego `odjazdy.txt` i sprawdź, czy są godziny i linie.

Adres do tablicy: ten z **Deploy → Pages**, zakończony ukośnikiem.

## C. Zapasowy adres w tablicy
1. Przytrzymaj ekran 4 sekundy i połącz telefon z siecią `Tablica-MPK` (hasło jest na ekranie).
2. Otwórz `192.168.4.1/` i wejdź w **Configure WiFi**. Nazwę sieci i hasło zostaw puste.
3. W pole **Zapasowy adres rozkładu** wpisz adres z punktu A albo B. Kliknij **Save**.

Tablica używa kopii tylko wtedy, gdy główny adres nie odpowiada albo ma rozkład starszy niż 18 godzin.
Gdy główne źródło zniknęło na dobre, wpisz adres kopii jako główny i zrób nową kopię.

## Gdy staną oba źródła
Najpewniej ZTP zmieniło adres albo format danych. Zajrzyj do ostatniego uruchomienia (GitHub: **Actions**, GitLab: **Build → Pipelines**).
Adresy ZTP są na górze plików `rozklad/zbuduj_rozklad.py` (rozkłady) i `program/src/main.cpp` (dane na żywo).
Po zmianie drugiego pliku trzeba skompilować program i wgrać go na płytkę, zobacz `README.md`.

## Wgranie programu na nową płytkę
Opis jest w `README.md`. `program/gotowe/tablica-mpk.bin` wgrywa się pod adres `0x0` i kasuje ustawienia,
`program/gotowe/tablica-mpk-aktualizacja.bin` pod `0x10000` i zostawia ustawienia.
Obraz krzywy, lustrzany albo czarny: naciskaj krótko BOOT na płytce, aż będzie prosty.
