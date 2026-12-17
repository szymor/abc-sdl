# Moje Pierwsze ABC — wersja SDL3

[![Build](https://github.com/szymor/abc-sdl/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/szymor/abc-sdl/actions/workflows/build.yml)
[![Licencja: MIT](https://img.shields.io/badge/licencja-MIT-blue.svg)](LICENSE)

Nowa wersja edukacyjnej gry dla dzieci **Moje Pierwsze ABC** (OPTIMUS NEXUS /
„WiT & Luk”, 1996), która działa na współczesnych systemach: Linuksie,
Windowsie i Androidzie.

Oryginał to program dla Windows 3.1 w 256 kolorach, którego nie da się dziś
łatwo uruchomić. Ten port napisano od zera w C i SDL3. Czyta on pliki
z oryginalnej płyty CD (sceny, obrazki, dźwięki, muzykę i filmy) i odtwarza je
tak, jak robiła to oryginalna gra.

> **Potrzebna jest własna płyta.** Repozytorium ani paczki do pobrania nie
> zawierają żadnych danych gry. Wystarczy obraz płyty (`.iso`, `.mdf`, `.bin`)
> albo skopiowany z niej folder.

<p align="center">
  <img src="docs/screenshots/ciuchcia.png" width="400" alt="Ciuchcia z wagonikami literek">
  <img src="docs/screenshots/literka-a.png" width="400" alt="Plansza literki A">
  <img src="docs/screenshots/telewizorek.png" width="400" alt="Telewizorek ze słowem ADAPTER">
  <img src="docs/screenshots/zgadywanka.png" width="400" alt="Zgadywanka">
</p>

## Pobieranie

Gotowe wersje, budowane automatycznie z najnowszego kodu, są w wydaniu
[`latest`](https://github.com/szymor/abc-sdl/releases/tag/latest):

| system | plik |
|--------|------|
| Linux x86_64 | `abc-sdl-linux-x86_64.tar.gz` |
| Windows x86_64 | `abc-sdl-windows-x86_64.zip` |
| Android | `abc-sdl-android-release.apk` |

## Pierwsze uruchomienie

Przy pierwszym uruchomieniu gra otwiera okno wyboru pliku. Wskaż obraz płyty
(`.iso` albo `.mdf`/`.bin`, np. z Alcohol 120%) lub plik `ABC.EXE` w folderze
z plikami płyty (obok niego muszą być katalogi `FRM/`, `WAV/`, `MIDI/`,
`AVI/`). Obraz jest czytany bezpośrednio, nic nie jest rozpakowywane.

Wybór zostaje zapamiętany w pliku `settings.ini`:

* Linux: `~/.local/share/abc-sdl/abc-sdl/`
* Windows: `%APPDATA%\abc-sdl\abc-sdl\`

Żeby wskazać płytę ponownie, uruchom grę z opcją `--choose-data`.

Na **Androidzie** aplikacja przy pierwszym uruchomieniu prosi o obraz płyty
albo folder z jej plikami i kopiuje dane do pamięci telefonu. Szczegóły
(po angielsku): [`docs/ANDROID.md`](docs/ANDROID.md).

## Co działa

Cała gra jest grywalna: wszystkie 294 sceny i wszystkie zabawy.

* ciuchcia z wagonikami wszystkich 24 literek,
* plansze literek z ukrytymi przedmiotami,
* telewizorek ze słowami, filmami i muzyką,
* kolorowanka (obrazek można zapisać jako PNG zamiast drukować),
* puzzle, składanka, szukanie szczegółów, labirynt,
* zgadywanki 1–4.

Muzyka to oryginalne pliki MIDI z płyty, grane na emulowanym układzie FM OPL3,
czyli tak, jak brzmiały w 1996 roku na kartach Sound Blaster.

Port w kilku miejscach poprawia błędy oryginału. Każdą poprawkę można wyłączyć
(`--original` wyłącza wszystkie); lista i uzasadnienia są w
[`docs/PLAN.md`](docs/PLAN.md#behaviour-original-port-fixes-and-port-additions).

## Sterowanie

| klawisz / akcja | działanie |
|-----------------|-----------|
| mysz, kliknięcie | wybór |
| najechanie myszą | odkrywa przedmioty na planszy literki |
| kółko myszy, ← → | przesuwanie ciuchci |
| dotyk (Android) | pierwsze dotknięcie odkrywa przedmiot, drugie go wybiera |
| Esc | zamknięcie okna, powrót do poprzedniej sceny albo wyjście |
| F11 / Alt+Enter | pełny ekran |
| F10 | sposób skalowania: dopasowane, całkowite, wygładzone |
| F12 | zrzut ekranu do katalogu `screenshots/` |

## Opcje uruchomienia

```
--data ŚCIEŻKA     obraz płyty albo folder z jej plikami (tylko na to uruchomienie)
--choose-data      ponowny wybór płyty w oknie wyboru pliku
--fullscreen       start na pełnym ekranie
--scale N          początkowy rozmiar okna: N × 640×480 (domyślnie 2)
--mute             bez dźwięku
--licenses         licencje użytych bibliotek
--help             wszystkie opcje
```

Zamiast `--data` można też ustawić zmienną środowiskową `ABC_DATA`.

## Kompilacja

Potrzebne są:

* kompilatory C17 i C++17, CMake ≥ 3.20,
* SDL3 (3.4 lub nowszy) i SDL3_mixer,
* biblioteki deweloperskie FFmpeg (libavformat, libavcodec, libswscale,
  libswresample) do filmów.

Emulator OPL3 (ymfm) i zestaw instrumentów (Freedoom GENMIDI) są dołączone do
repozytorium, patrz [`third_party/LICENSES.md`](third_party/LICENSES.md).

Arch Linux:

```bash
sudo pacman -S base-devel cmake sdl3 sdl3_mixer ffmpeg
```

Na innych dystrybucjach SDL3 i SDL3_mixer mogą jeszcze nie być dostępne
w pakietach i trzeba je zbudować ze źródeł. Na Windowsie najprościej użyć
MSYS2 (tak budowana jest wersja z CI).

Pobranie i kompilacja:

```bash
git clone --recursive https://github.com/szymor/abc-sdl.git
cd abc-sdl
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/abc-sdl
```

Wersję na Androida buduje się Gradle'em, patrz
[`docs/ANDROID.md`](docs/ANDROID.md).

## Dla programistów

Opis budowy silnika, narzędzia diagnostyczne, testy, porównanie z oryginałem
uruchomionym pod Wine i plany rozwoju są w
[`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) (po angielsku). Port opiera się na
specyfikacji z analizy oryginału w repozytorium
[`abc-re`](https://github.com/szymor/abc-re/tree/master/docs).

## Licencja

Kod portu jest na licencji MIT (patrz [`LICENSE`](LICENSE)). *Moje Pierwsze
ABC* i cała jego zawartość to © 1996 OPTIMUS NEXUS / „WiT & Luk”. Repozytorium
ani żadna paczka nie zawierają danych gry; port czyta je z Twojej płyty.
