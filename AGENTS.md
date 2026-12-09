# NotchDock · Projektübergabe für Codex

Stand vom 9. Dezember 2026. Aktuelle Produktversion ist 0.1.6.0, der zugehörige Release-Tag ist `v0.1.6.0`. Auf einem neuen Rechner genügt als Einstieg die Anweisung „Lies AGENTS.md und arbeite auf diesem Stand weiter.“ Lies anschließend die zum Auftrag passenden Quelldateien und Prüfschritte. Diese Übergabe hält den Funktionsstand fest. Der Quellcode ist maßgeblich für technische Details.

## Projekt und Arbeitsweise

NotchDock ist eine native Windows-Desktop-App mit einer interaktiven Notch am oberen Rand und einer optionalen Ersatz-Taskleiste am unteren Rand. Die Notch bündelt Medien, Dateien, Zwischenablage, Widgets, Schnellsteuerung, Launcher und Audio/Kamera. Dazu kommen Desktop-Uhr, lokale Dateiübertragung ans Handy und eine Spielleiste. Die App ist für Windows 10 und 11 gedacht. Der aktuelle Build und die jüngsten Funktionstests liefen unter Windows 11. Die vollständige Abnahme auf beiden Windows-Versionen steht aus.

- Produktname und Release-Datei heißen **NotchDock** und `NotchDock.exe`. Die früheren Namen waren IslandOverlay und Komma. CMake-Projekt und Target heißen NotchDock. Einige Win32-Fensterklassen, Registry-Pfade und der Ordner für Aufnahmen behalten aus Kompatibilitätsgründen IslandOverlay. Der Windows-Autostart verwendet intern den Wertnamen `Komma`.
- Git-Wurzel ist der Ordner mit dieser Datei. CMake-Projekt und Quellen liegen in [NotchDock](NotchDock).
- Den vorhandenen C++20-/Win32-Stack beibehalten. Die App verwendet Direct2D, DirectWrite, WIC, COM/OLE, C++/WinRT und Windows-System-APIs. Es gibt keine externen Bibliotheken zum Installieren.
- Die passive Notch und Taskleiste arbeiten ohne Aktivierung beim Darüberfahren. Globale Tastenkürzel, Dialoge und gezieltes Aktivieren eines Fensters sind eigene Eingabepfade. Bei Änderungen Fokus, DPI, Monitorwechsel, Timer-Lebensdauer und Ressourcenfreigabe mitprüfen.
- Für Regressionstests [TESTPLAN.md](NotchDock/TESTPLAN.md) nutzen. Schwarz ist der Standard, während der Wiedergabe läuft der kompakte Visualizer mit 50 ms und ein belegtes Kürzel verhindert den App-Start nicht. Pro Windows-Sitzung läuft nur eine Instanz. Der Taskleisten-Helfer hält den Instanzschutz bei einem Absturz bis zur Wiederherstellung.

## Aktueller Funktionsstand

| Bereich | Implementiert und zu beachten |
| --- | --- |
| Notch und Insel | Bündige Notch oder schwebende Insel am oberen Rand des Hauptmonitors. Kompakte und ausgeklappte Ansicht, Hover nach ungefähr 350 ms, `Strg+Alt+N` und `Esc`, Vektor-Icons, Per-Monitor-DPI. |
| Medien | Windows-Mediensitzungen über GSMTC, Play/Pause und Titelsprung, asynchrones Cover, Fortschritt und Scrubbing bei unterstützter Timeline. Kompakt bleiben bei Pause Cover und vier ruhende Punkte oder Pixel sichtbar. Bei Wiedergabe animieren sich die Balken bzw. Pixel. Die Lautstärke steuert das Windows-Standard-Ausgabegerät. |
| Cover und Songtexte | Wahl zwischen schlichtem Musikhintergrund und weichgezeichneten horizontalen Coverfarben. Der Songtextbereich nutzt synchronisierte LRCLIB-Zeilen und speichert Treffer und fehlende Treffer für die laufende Sitzung. |
| Dateiablage | Lokales OLE-Drag-and-drop in beide Richtungen. Dateipfade werden für die laufende Sitzung gehalten. Einträge lassen sich entfernen, fehlende Quellen werden markiert und Quelldateien bleiben beim Leeren erhalten. |
| Handy-Transfer | QR-Code mit befristetem Link zu einem lokalen IPv4-HTTPS-Server. Im selben Netz kann das Handy Dateien aus der Ablage herunterladen und eigene Dateien hochladen. Eingehende Dateien landen im Unterordner Eingang des konfigurierten Ziels (Standard Downloads\NotchDock\Eingang). Die Notch meldet den Empfang kurz, fügt die Datei der Ablage hinzu und bietet im Popup einen Explorer-Zugang. Die Freigabe lässt sich auch bei leerer Ablage öffnen. Der QR-Link öffnet die Kopplungsseite. Das QR-Popup zeigt vor der PIN-Eingabe die ersten 12 Hex-Zeichen des SHA-256-Zertifikatfingerabdrucks. Ein sechsstelliger Code aus der Notch schaltet einen Browser für beide Richtungen frei. Nach fünf Fehlversuchen ist die Kopplung gesperrt. Uploads sind auf 256 MiB pro Datei begrenzt. Im normalen Modus zählen beide Richtungen gegen 1 GiB und 100 Dateien. Die Sitzung endet beim Schließen, beim Programmende oder nach fünf Minuten. Der einmal zufällig gewählte Port bleibt gespeichert und wird bei Konflikt neu gewählt. Ein neuer QR-Pfad ist bei jeder Freigabe Pflicht. Gemerkte Browser nutzen ein rotierendes 256-Bit-Token aus dem origin-gebundenen localStorage. Neue Geräte brauchen PIN und Zustimmung auf Handy und PC. Maximal zehn Einträge, 90 Tage ohne Nutzung. Die Verwaltung liegt unter **Einstellungen → Handy-Transfer**. Die Adresswahl berücksichtigt private IPv4-Netze und Link-Local und bevorzugt physische LAN-Adapter mit IPv4-Gateway. Peers müssen im selben Subnetz liegen. Verlust oder Änderung der gebundenen Adresse oder NLM-Kategorie beendet die Freigabe. Öffentliche und unbekannte Netze brauchen standardmäßig eine Bestätigung. Der strenge Modus ignoriert gemerkte Geräte, verlangt eine achtstellige PIN und Zustimmung in der Notch und endet nach einer Datei, drei falschen PINs mit Kopplungssperre oder spätestens zwei Minuten. Der Dateitypfilter lässt sich nur für den normalen Modus abschalten. |
| Taskleiste | NotchDock blendet die native Haupt-Taskleiste aus und blendet sie beim Beenden wieder ein. Ein Hilfsprozess übernimmt die Wiederherstellung nach unerwartetem Ende. Der Elternprozess wartet auf seine Bereitschaft und vererbt nur vier dafür benötigte Handles. Eingeklappt sind nur offene Fenster sichtbar. Der Pfeil zeigt zusätzlich selbst angeheftete Apps. Per Rechtsklick lassen sich Fenster schließen und Apps anheften oder lösen. Anheftungen bleiben unter `HKCU\Software\IslandOverlay\Taskbar` gespeichert. Startknopf und Windows-Taste öffnen das Standard-Windows-Startmenü. Schnelleinstellungen, WLAN-Liste und Kalender verwenden Windows-Oberflächen. |
| Zwischenablage | Mausrad zum Blättern, auch in Ablage und Gerätelisten. Sitzungsverlauf für Text, Links, Bilder und Dateilisten mit Filtern, Bildminiaturen und Wiederherstellen. Der Verlauf bleibt lokal im Speicher. Ein Worker übernimmt Clipboard-Zugriff, Miniatur-Dekodierung und Budgetprüfung. Die Oberfläche übernimmt fertige Zustände. Windows-Markierungen zum Ausschluss aus dem Verlauf werden berücksichtigt. |
| Widgets und Desktop-Uhr | Widget-Kacheln lassen sich aus der Notch auf den Desktop ziehen und bleiben im Tab verfügbar. Der Fokus-Timer hat einen gemeinsamen Zustand. Die separate Desktop-Uhr im Mond-Stil zeigt immer englische Wochentage und Monatsnamen, das Datum und die Uhrzeit im 12-Stunden-Format. Sie lässt sich in den Einstellungen einblenden und bleibt direkt über dem Windows-Desktop. Sie bevorzugt lokal installiertes Anurati Pro, unterstützt auch Anurati und fällt auf eigene Vektor-Buchstaben zurück. Anurati Pro ist kostenpflichtig. Bei fehlender Schrift bietet die Desktop-Uhr-Seite Links zur Website des Autors und zu den Windows-Schriftarten. Download und Installation erfolgen durch den Nutzer. Das Hauptfenster aktualisiert bei `WM_FONTCHANGE` die DirectWrite-Erkennung, den Einstellungsstatus und die Uhr. Die Schriftdatei gehört weder ins Repo noch in den Installer. |
| Schnellsteuerung | Systemlautstärke, Stumm, Helligkeit, WLAN, Bluetooth, Stromstatus und verfügbare Energiepläne. Helligkeit reagiert bereits beim Ziehen, sofern Display und Treiber WMI oder DDC/CI unterstützen. |
| Launcher | Screenshot, Windows-Snip, direkte Bildschirmaufnahme als MP4 mit sichtbarem Mauszeiger und Zielrate 60 FPS. Gespeicherte Launcher-Plätze für Apps und Verknüpfungen nutzen nach Möglichkeit die echten Windows-App-Symbole. Die tatsächlich erreichte Aufnahmerate hängt vom Gerät ab. |
| Audio und Kamera | Ausgabe-, Eingabe- und Kameraauswahl, Pegelbalken für Ausgabe und Mikrofon, Mikrofon-Stummschaltung und Kameravorschau. Die Auswahl ändert die Windows-Standardgeräte nicht. Standard-Hotkey für das Mikrofon ist `Strg+Alt+M`. |
| Einstellungen | Fest in der Arbeitsfläche des Hauptmonitors zentrierte, nicht verschiebbare und bei Platzmangel proportional skalierte Einstellungsansicht mit linker Seitenleiste für **Darstellung**, **Tastenkürzel**, **Desktop-Uhr** und **System**. Notch- und Mikrofon-Hotkey sind konfigurierbar. Die Darstellung bietet Form, Grundfarbe und Akzent, Visualizer, Musikhintergrund sowie **Vollfarbe** oder **Glas**. |
| Live-Glas | Notch, Taskleiste und Einstellungen verwenden denselben getönten Lichtverlauf und Lichtsaum. Der tatsächliche Desktop-Ausschnitt hinter jeder Fläche wird verkleinert, weichgezeichnet und an den Rändern verzerrt. Inhalte werden danach scharf darüber gezeichnet. Dafür werden die drei Fenster im Glasmodus bei unterstützten Bildschirmaufnahmen ausgeblendet. Wenn Windows die Aufnahme-Ausnahme verweigert, bleibt die getönte transparente Fläche als Rückfall. Der Modus erhöht die Abtastaktivität. |
| System | Kippschalter für **Autostart**, **Fenster hinter der Taskleiste** und **Spielleiste**. Mit dem zweiten Schalter reicht die Arbeitsfläche auf dem Monitor der ersetzten Taskleiste bis zum unteren Rand. Bereits maximierte Fenster können mitwachsen. Beim Ausschalten oder Beenden wird die ursprüngliche Arbeitsfläche bzw. Einstellung der Windows-Taskleiste wiederhergestellt. |
| Spielleiste | Schmale Leiste am oberen Rand einer aktiven randlosen Vollbildanwendung, ohne Fokuswechsel. Zeigt FPS aus DXGI-Present-Ereignissen, CPU-, GPU- und RAM-Auslastung, Downloadrate und Uhrzeit. GPU-Temperatur erscheint, wenn der Treiber einen Messwert liefert. CPU-Temperatur fehlt. DXGI-Present-Rate ist keine Messung der tatsächlich angezeigten Einzelbilder. Ohne passende ETW-Rechte oder Present-Ereignisse erscheint bei FPS ein Strich. Die Erkennung basiert auf Fenstergrenzen. Auch andere randlose Vollbildanwendungen können die Leiste auslösen. Exklusives Vollbild ist nicht abgenommen. |
| Alt+Tab | Standard delegiert an Windows. Coverflow, Fächer, Würfel, Snap-Zoom, Gleitschiene, Spring und Fade-Scale zeigen frei schwebende Fensterkarten. Installationen mit dem alten Einstellungsschlüssel `WindowSwitcher` starten im Standardmodus. Ohne alternatives Fenster bleibt Alt+Tab bei Windows. Verschwindet das ausgewählte Fenster, versucht der Umschalter ein anderes geeignetes Fenster. |
| Vorschauen | Taskleisten-Hover nutzt DWM und für unterstützte Medienfenster Windows Graphics Capture. D3D11-Readback wartet auf einem späteren UI-Tick ohne GPU-Blockierung. Größenwechsel bauen den Framepool neu auf. |
| Stabilität | Ein Laufzeit-Renderfehler lässt das Hauptfenster aktiv. Der Renderer versucht einen Neuaufbau mit gestaffelten Wartezeiten und kann auf Vollfarbe zurückfallen. Kamera und Helligkeit nutzen jeweils serielle Worker. Die Taskleiste wird beim Beenden früh wiederhergestellt. |

## Einstieg in den Quellcode

Alle genannten Dateien liegen relativ zum CMake-Projektordner.

| Datei oder Modul | Aufgabe |
| --- | --- |
| `src/main.cpp` | Win32-Nachrichten, Fenster und Eingaben, Direct2D-Rendering, Tabs, Timer, Z-Reihenfolge und Zusammenspiel der Module. |
| `src/settings.*`, `src/palette.h` | Einstellungen, feste Position auf dem Hauptmonitor, Seitenleiste und Kippschalter, Registry, Hotkey-Registrierung und Farbpaletten. |
| `src/desktop_clock.*`, `src/clock_glyphs.h` | Dreizeilige Desktop-Uhr, Systemfont-Erkennung und Glyphen-Fallback, Vektor-Buchstaben und testbare Datums- und Zeitformate. |
| `src/glass.h`, `src/glass_backdrop.h` | Gemeinsame Farb- und Randverläufe, Hintergrundabtastung, Weichzeichnung, Randverzerrung und Komposition. |
| `src/dock.*` | Ersatz-Taskleiste mit nativem Windows-Start, Shell-Ereignisse, App-Symbole, Fensterliste, Netzwerk, Reservierung der Arbeitsfläche und Rückstellung über `--recover-taskbar`. |
| `src/media.*`, `src/lyrics.*`, `src/volume.*` | Windows-Mediensteuerung, synchronisierte Texte und Audio-Endpunktlautstärke. |
| `src/shelf.*`, `src/clipboard.*`, `src/phone_share.*`, `src/phone_devices.*`, `src/qr.cpp` | Dateiablage, Zwischenablageverlauf, lokaler Download und QR-Code. |
| `src/widgets.*`, `src/controls.*`, `src/display_brightness.*` | Widget-Zustand und Messwerte, Radio- und Energieoptionen, Displayhelligkeit. |
| `src/launcher.*`, `src/recorder.*`, `src/call_devices.*` | App-Launcher, Bildschirmaufnahme, Audio-Geräte und Kamera. |
| `src/game_strip.*` | Vollbilderkennung, nicht aktivierendes Fenster, DXGI-ETW, Windows-Leistungszähler, GPU-Sensor und Netzwerkrate. |
| `src/window_switcher.*`, `src/window_preview_capture.*` | Tastatur-Hook und animierte Fensterkarten, DWM-Vorschau sowie WGC-/D3D11-Fallback für Live-Inhalte. |
| `src/diagnostics.*` | Asynchrone, größenbegrenzte JSON-Zeilen mit festen Ereigniscodes und ohne Nutzdaten. |
| `src/app.rc`, `src/app.manifest` | Windows-Dateidetails und DPI-Manifest. |

### Ausführung und Lebenszyklus

- Die UI verarbeitet Nachrichten auf dem Win32-Thread. Zustände aus Medien-Callbacks und Workern werden per Fensternachricht veröffentlicht. Clipboard, Kamera, Helligkeit, Songtexte, Transfer, Aufnahme und Diagnose erledigen blockierende Arbeit auf ihren jeweiligen Workern.
- Der Session-Mutex schützt die Hauptinstanz. Der separate Recovery-Pfad läuft vor der Instanzprüfung und hält den Schutz bis zum Abschluss einer Wiederherstellung. Bei fehlender Helferbereitschaft bleibt die native Taskleiste sichtbar und die optionale Ersatzleiste startet nicht.
- Besondere Risiken sind Monitor- und DPI-Wechsel, gleichzeitige Geräte- und Fensternachrichten sowie das Ende von Capture-, Netzwerk- oder COM-Vorgängen. Hintergrundzugriffe beim Beenden abbrechen, Fensterreferenzen lösen und die Taskleiste vor dem Warten auf Worker zurückgeben.

### Daten und Verbindungen

- Einstellungen und Launcher-Plätze sind benutzerbezogen unter `HKCU\Software\IslandOverlay\Appearance` und `HKCU\Software\IslandOverlay\Launcher` gespeichert. Git oder eine kopierte EXE übertragen diese Werte nicht. Launcher-Verknüpfungen können auf dem anderen Rechner andere Pfade benötigen.
- Der Autostart speichert den vollständigen EXE-Pfad im Windows-Anmelde-Autostart des jeweiligen Benutzers. Nach dem Verschieben der EXE den Autostart am neuen Ort neu setzen. Deaktivierter Autostart wird beim Kopieren und Build nicht automatisch eingeschaltet.
- Zwischenablageverlauf und Dateiablage werden nicht synchronisiert. Aufnahmen liegen lokal im Windows-Ordner **Videos** unter `IslandOverlay`.
- Der Songtextabruf fragt LRCLIB per HTTPS mit Titel und Interpret an. Der User-Agent enthält Produktversion und Repository-URL. Vorübergehende Fehler werden begrenzt wiederholt. Retry-After wird berücksichtigt und bei einem endgültigen Fehler ist ein manueller Neuversuch möglich. Die Handyfreigabe nutzt HTTPS mit sitzungsbezogenem Selbstsignaturzertifikat im lokalen Netz und benötigt gegebenenfalls eine Freigabe in der privaten Windows-Firewall. Empfangene Dateien landen in NotchDock unter dem in Windows konfigurierten Download-Ordner, der umgeleitet oder synchronisiert sein kann. Wenn Windows die Herkunftsmarkierung Zone.Identifier dort nicht schreiben kann, wird der Upload verworfen und der Browser erhält eine Fehlermeldung. Es gibt kein Konto, keinen Cloud-Sync und keine Projekt-API-Schlüssel.

## Auf dem anderen Rechner bauen und starten

### Lokale Diagnose

Die Dateien unter `%LOCALAPPDATA%\NotchDock\Diagnostics` enthalten UTC-Zeit, Modul, fest codierten Ereignisnamen, Code-Typ und numerischen Fehlercode. Das Log rotiert bei 512 KiB und hält eine vorherige Datei. Clipboard-Daten, Songtitel, Dateipfade, URLs und Sitzungstokens sind keine Diagnosefelder.

### Windows-Build

**Entwicklung:** Git und Visual Studio 2022 Build Tools mit der Workload **Desktopentwicklung mit C++**, MSVC v143 für x64/x86, Windows 11 SDK **10.0.26100** mit C++/WinRT-Headern und die **C++-CMake-Tools für Windows** installieren. CMake muss mindestens Version 3.21 haben. Die PowerShell bzw. Developer PowerShell soll `cmake` finden.

Im geklonten Repository ausführen:

```powershell
Set-Location './NotchDock'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
& .\build\Release\NotchDock.exe
```

Ein bereits laufendes NotchDock regulär schließen, bevor der gleiche EXE-Pfad neu gebaut wird. Die Ersatz-Taskleiste benötigt unter normalen Bedingungen keinen Administratorstart. Zum separaten Test der Notch die App mit `--no-taskbar` starten. Der oben gezeigte Build erzeugt `NotchDock/build/Release/NotchDock.exe` relativ zur Git-Wurzel.

**Nur nutzen:** Die bereitgestellte Setup-EXE pro Benutzer installieren. Das Setup-Paket verwendet einen statisch verlinkten MSVC-Build. Der normale CMake-Entwicklerbuild verwendet weiterhin die dynamische MSVC-Laufzeit. Die Hardware-Abnahme für Windows 10 und 11 steht aus.

### Tests und CI

Fallback-Glyphen sind eigene Entwürfe nach den dokumentierten Konstruktionsregeln, ohne Vorlage. Das optionale Werkzeug zum Erzeugen des Vorschaublatts wird separat gebaut. Im CMake-Projektordner mit `cmake -S . -B build -DNOTCHDOCK_DEV_TOOLS=ON` konfigurieren, mit `cmake --build build --config Release --target NotchDockGlyphSheet` bauen und `build/Release/NotchDockGlyphSheet.exe` ausführen. Die PNG-Datei liegt unter `%TEMP%\NotchDock-glyphsheet.png`. Der reguläre App-Build und der Installer enthalten das Werkzeug nicht.

Im Ordner `NotchDock` konfigurieren, bauen und testen.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DNOTCHDOCK_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

Die Testoption ist standardmäßig aus. Der erste Test-Build bezieht doctest über FetchContent. Das Konsolen-Target prüft Dateinamen, Richtlinien, PIN und Transfer-Requests, Windows-Schlüssel, TLS-Loopback, deterministische HTTP-/TLS-Mutationen, LRC, QR und Clipboard-Budget ohne Fenster oder COM-Initialisierung. Der Build-Workflow führt dieselben Schritte bei Pushes und Pull Requests auf `windows-2022` aus. Bei Fehlern hängt er das Build- und Testprotokoll als Artefakt an.

### Installer bauen und abnehmen

`scripts/build_installer.ps1` aus der Git-Wurzel aufrufen. Der Build braucht Inno Setup 6.3 oder neuer. Mit `-IsccPath` kann ein eigener Compilerpfad, mit `-KeepBuild` ein aufzubewahrendes Staging aktiviert werden. Das Skript konfiguriert einen frischen x64-Release mit `-DNOTCHDOCK_STATIC_RUNTIME=ON`, prüft Architektur und Importe per `dumpbin` und gibt eine Setup-EXE unter `dist\` aus. Der Payload besteht aus `NotchDock.exe`. Der Recovery-Helfer ist ein Startmodus derselben EXE. Versionsquelle ist `src/app.rc`.

`installer/NotchDock.iss` verwendet eine feste App-ID, den Pro-Benutzer-Modus, `{autopf}\NotchDock` und x64-Installationsmodus. Startmenü, Desktop und Autostart sind Aufgaben. Der Autostart verwendet dieselbe HKCU-Run-Identität `Komma` wie die Anwendung. Die Deinstallation entfernt den Eintrag, wenn er auf diese Installation verweist. Interaktiv kann man zusätzlich NotchDock-Einstellungen, Launcher-Plätze, Anheftungen und gekoppelte Geräte aus der Registry löschen. Die Voreinstellung und stille Deinstallationen behalten diese Daten. Updates löschen sie nicht.

Bei Update und Deinstallation sendet Setup `WM_CLOSE` und wartet höchstens 30 Sekunden auf das Verschwinden des Notch-Fensters und den Session-Mutex. Nach regulärem Ende reserviert Setup den Mutex bis zum Abschluss. Falls nötig, versucht Setup erst danach, die Windows-Taskleiste einzublenden. Bei weiter laufenden Prozessen oder fehlender Taskleisten-Wiederherstellung bricht Setup ab. Der Shutdown-Pfad ist beim Ändern von Fensterklasse, Mutex oder Taskleisten-Helfer gemeinsam mit dem Installer zu pflegen.

Offene Abnahme auf frischen Windows-10-/11-x64-Systemen im Standardkonto ohne zusätzliche VC++-Laufzeit durchführen. Installieren, erneut anmelden, über eine laufende ältere Version aktualisieren und bei laufender Ersatz-Taskleiste deinstallieren. Windows N mit und ohne Media Feature Pack sowie die Abbruchfälle prüfen.

Für wiederholbare Pakete dieselben Versionen von MSVC, SDK, CMake und Inno Setup verwenden. Vor kommerzieller Veröffentlichung die [Inno-Setup-Lizenz](https://jrsoftware.org/inno-setup/purchase) prüfen.

Optional lässt sich das Setup mit einem Authenticode-Zertifikat und RFC-3161-Zeitstempel signieren. `<Setup-EXE>` und `<RFC3161-URL>` durch den Dateipfad und die Zeitstempel-URL des Zertifikatsanbieters ersetzen.

```powershell
signtool sign /a /fd SHA256 /tr "<RFC3161-URL>" /td SHA256 "<Setup-EXE>"
signtool verify /pa /v "<Setup-EXE>"
Get-FileHash -Algorithm SHA256 -LiteralPath "<Setup-EXE>"
```

Für einen signierten Payload die App-EXE vor dem Inno-Setup-Lauf signieren. Den veröffentlichten SHA-256-Hash nach der Signatur neu ermitteln.

## Auf GitHub und dem Hauptrechner weiterarbeiten

Das Repository ist öffentlich. Der Clone liefert den publizierten Commit. Vergleiche auf dem bisherigen Rechner `git status --short --branch` vor dem Wechsel und übertrage den geprüften Stand, sofern er dort noch lokal liegt. Die Registry, Empfangsdateien, Aufnahmen, Diagnoseprotokolle und Entwicklerpfade gehören nicht ins Repository. [NotchDock auf GitHub](https://github.com/ObdachloserAffe/NotchDock)

```powershell
git clone https://github.com/ObdachloserAffe/NotchDock.git
Set-Location NotchDock
git log -1 --oneline
```

Öffne den Klon in Codex und lass diese Datei lesen. Baue anschließend zuerst aus einem leeren Build-Verzeichnis. Native Taskleiste, eigene Alt+Tab-Modi und Gerätezugriff auch im Benutzerkonto ohne Administratorrechte prüfen.

### GitHub-Release

Produktversion in `NotchDock/src/app.rc` setzen, committen und auf `main` pushen. Anschließend den passenden vierteiligen Tag auf dem Release-Commit veröffentlichen.

```powershell
git tag -a v0.1.0.0 -m "NotchDock 0.1.0.0"
git push origin refs/tags/v0.1.0.0
```

`.github/workflows/release.yml` nutzt Inno Setup auf `windows-2022` und baut den getaggten Quellstand mit `scripts/build_installer.ps1`. Vor dem Paketbau laufen die x64-Release-Unit-Tests. Der Release enthält die zum Tag passende x64-Setup-EXE und die zugehörige .exe.sha256-Datei. Ein manueller Lauf verwendet einen vorhandenen Tag. Prüfe nach dem Lauf unter **Releases**, ob der Installer vorhanden ist.

## Bisher verifiziert

- 27.11.2026 · Setup 0.1.0.0 auf Windows 11 Build 26200 · frischer x64-Paketbuild ohne dynamische MSVC-/UCRT-Importe · I1/I3/I4 bestanden, I2 teilweise, I5 offen · R1/R5 mit 60,00 MP4-Samples/s und ohne PTS-Abstand über 25 ms, Dekodierung und Sichtprüfung offen. Messwerte, SHA-256 und Gerätestatus stehen im [Abnahmelauf](NotchDock/HARDWARE-ABNAHME.md#lokaler-abnahmelauf-2026-11-27).

- Single-EXE-Setup mit Inno Setup 6.7.3 und statischem x64-Payload unter Windows 11 geprüft. Installation ins separate Testverzeichnis, erneutes Setup bei laufender Ersatz-Taskleiste und Deinstallation bei laufender App waren erfolgreich. Autostart und Rückkehr der Windows-Taskleiste wurden kontrolliert. Die Hardware-Abnahme auf frischen Windows-10-/11-Systemen bleibt offen.

- x64-Release mit MSVC v143 und Windows SDK 10.0.26100 unter Windows 11. Zweitstarts mit und ohne `--no-taskbar` beenden sich. Erzwungenes Ende des Hauptprozesses blendete die native Taskleiste wieder ein. Verspätete Helferbereitschaft ließ native Taskleiste und Arbeitsfläche intakt.
- Zwei injizierte Renderfehler wurden beim selben Notch-Fenster und laufender Taskleiste überwunden. Die Live-Vorschau lieferte nach einer Größenänderung neue Bilddaten. Die Alt+Tab-Zielprüfung erkannte einen leeren Testdesktop und verwarf ein geschlossenes Fenster.
- Der lokale HTTP-Test deckte Browser-Kopplung, Autorisierung beider Richtungen, Sperre nach fünf Fehlversuchen, doppelte Dateinamen, `ZoneId=3` und den simulierten Markierungsfehler ab. Eine stockende Verbindung ließ sich abbrechen.
- Isolierte Prüfläufe deckten die Clipboard-Budgetgrenze und das Leeren bei ausstehender Verarbeitung, erneuten Abruf desselben Songs nach simulierter HTTP-429-Antwort sowie Logfelder und Rotation ab.

## Offene Hardware-Abnahme und Fahrplan

Für Messwerte und Testergebnisse die [Hardware-Abnahmevorlage](NotchDock/HARDWARE-ABNAHME.md) verwenden.

| Bereich | Offene Prüfung |
| --- | --- |
| Windows 10 und 11 | Sauberer Start und Neustart im Standardkonto, Anmeldung mit Autostart, Taskleisten-Recovery bei Explorer-Neustart und Abmeldung, Wechsel der Monitoranordnung, DPI 100/150/200 %, Energie sparen und Aufwachen. |
| Live-Glas | CPU, GPU, Bildzeit und Energiebedarf für Vollfarbe und Glas an Notch, Taskleiste und Einstellungen separat messen. Lesbarkeit sowie Verhalten bei deaktivierter Capture-Ausnahme prüfen. |
| Vorschauen und Alt+Tab | Verdeckte und minimierte Fenster, Firefox mit Video, Wechsel von DPI und Monitor beim Hover, Vordergrundrückgabe und Fensterverlust beim Umschalten prüfen. |
| Aufnahme | Tatsächliche FPS, ausgelassene Frames, Dateigröße, Dauer und Finalisierung bei CPU-/GPU-Last messen. Aufnahme während Grafikfehler, Monitorwechsel und Beenden prüfen. |
| Geräte und Transfer | Kamerawechsel, langsames DDC/CI, Audiogerätewechsel, Firewall und echte Mobilbrowser testen. Ein Ziel ohne Alternate Data Streams für den Upload prüfen. |
| Langzeittest | Working Set, Private Bytes, GDI-Objekte, Handles und Threads bei mehrstündiger Nutzung und wiederholtem Öffnen von Glas, Vorschauen, Kamera, Clipboard und Transfer protokollieren. |
| Spielleiste | FPS und Sensorwerte in echten Spielen auf unterschiedlichen GPUs abnehmen. CPU-Temperatur und exklusives Vollbild sind offen. |

1. Hardware-Abnahme nachvollziehbar mit OS-Build, Treiber, Display-Skalierung und Messwerten dokumentieren. Für reproduzierbare Durchläufe den [Testplan](NotchDock/TESTPLAN.md) verwenden.
2. Automatisierten Release-Build mit dem ersten Tag abnehmen und Regressionstests für Shell-Recovery, Transfer und Worker-Lebensdauer einrichten.
3. Der Handy-Transfer nutzt Schannel und einen nicht exportierbaren ECDSA-P-256-Container im Benutzer-Scope. Die Schlüsselbereinigung läuft beim Sitzungsende und vor dem App-Start. PIN-basierter Schlüsselaustausch bleibt eine mögliche Weiterentwicklung. `HKCU\Software\IslandOverlay\PhoneShare` speichert Port, Schalter und Geräte-ID, SHA-256, Kategorie sowie UTC-Zeitpunkte.
4. Vor Vertrieb den Installer auf Zielhardware abnehmen sowie Signierung, Veröffentlichung und Support-Ablauf festlegen. Lizenz, Datenschutztexte und Freigabe der externen Dienste klären.
