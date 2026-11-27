# NotchDock

NotchDock bringt Medien, Dateien und Schnellzugriffe in eine interaktive Notch am oberen Bildschirmrand. Dazu kommen eine optionale Ersatz-Taskleiste und animierte Fensterwechsel. Das Projekt zielt auf Windows 10 und 11 x64. Der aktuelle Entwicklungsstand wurde unter Windows 11 gebaut und getestet. Die vollständige Hardware-Abnahme steht noch aus.

## Was NotchDock bietet

- **Medien und Songtexte** mit Cover, Wiedergabesteuerung, Fortschritt und synchronisierten Lyrics, sofern Player und Songtextdienst die Daten liefern.
- **Dateiablage und Handy-Transfer** per Drag-and-drop und QR-Code. Dateien lassen sich in beide Richtungen übertragen.
- **Zwischenablage-Verlauf** für Text, Links, Bilder und Dateien, mit Bildvorschau und Wiederherstellen.
- **Desktop-Werkzeuge** mit Widgets, Fokus-Timer, Desktop-Uhr, Schnellsteuerung, Mikrofon-Stummschaltung und Kameravorschau.
- **Launcher und Aufnahme** mit eigenen App-Verknüpfungen, Screenshot, Snip und MP4-Bildschirmaufnahme mit Mauszeiger. Die Aufnahme hat eine Zielrate von 60 FPS.
- **Darstellung und Fensterwechsel** mit Vollfarbe oder Live-Glas, optionaler Ersatz-Taskleiste, Alt+Tab in den Modi Standard, Fächer und Würfel sowie einer Spielleiste für randlose Vollbildfenster.

## Installation und Start

Wenn dir ein x64-Paket bereitgestellt wurde, entpacke es in einen festen Ordner und starte `NotchDock.exe`. Für die normale Nutzung sind keine Administratorrechte erforderlich. Wenn Windows beim Start eine fehlende MSVC-Laufzeit meldet, installiere das Microsoft Visual C++ Redistributable für x64. [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)

Beim normalen Start übernimmt NotchDock die Haupt-Taskleiste. Für einen ersten Test mit der Windows-Taskleiste starte NotchDock mit `--no-taskbar`. Beende eine bereits laufende Instanz zuvor regulär. Beim Beenden wird die Windows-Taskleiste wieder eingeblendet. Ein Helfer übernimmt die Wiederherstellung bei einem Absturz des Hauptprozesses.

Standardmäßig öffnet sich die Notch beim Darüberfahren oder mit **Strg+Alt+N**. **Strg+Alt+M** schaltet das Mikrofon stumm oder wieder an. Die Kürzel lassen sich in den Einstellungen ändern.

## Aus dem Quellcode bauen

Du benötigst Git, CMake ab 3.21, Visual Studio 2022 Build Tools mit **Desktopentwicklung mit C++**, MSVC v143 für x64/x86 und das Windows 11 SDK 10.0.26100 mit C++/WinRT-Headern. Die Befehle laufen in der Developer PowerShell aus der Repository-Wurzel.

```powershell
Set-Location './IslandOverlay-Milestone1/IslandOverlay'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
& .\build\Release\NotchDock.exe --no-taskbar
```

Für die Ersatz-Taskleiste starte die EXE anschließend ohne `--no-taskbar`. Für Entwicklung, Architektur und Abnahme findest du weitere Details in der [Projektübergabe](AGENTS.md) und im [Testplan](IslandOverlay-Milestone1/IslandOverlay/TESTPLAN.md).

## Netzwerk, Daten und Geräte

- **Handy-Transfer.** Öffne **Ablage → Handy-Transfer**, scanne den QR-Code und gib am Handy den sechsstelligen Code von der Notch ein. Ein gekoppelter Browser kann fünf Minuten lang Dateien senden und empfangen. Die Verbindung verwendet unverschlüsseltes HTTP im lokalen Netz. Nutze dafür ein vertrauenswürdiges Netz. Empfangene Dateien landen in `NotchDock` unter dem in Windows konfigurierten Download-Ordner. Der Ordner kann synchronisiert sein. Kann Windows die Herkunftsmarkierung nicht speichern, wird der Upload verworfen.
- **Songtexte.** Der geöffnete Songtextbereich fragt bei LRCLIB über HTTPS nach Titel und Interpret. Songtexte hängen von einem passenden Treffer ab.
- **Lokale Daten.** Dateiablage und Zwischenablage-Verlauf sind sitzungsgebunden. Aufnahmen liegen im Windows-Ordner **Videos** unter `IslandOverlay`. Fehlerprotokolle liegen unter `%LOCALAPPDATA%\NotchDock\Diagnostics`. Sie erfassen feste Ereignisnamen und Fehlercodes ohne Clipboard-Daten, URLs oder Sitzungstokens.
- **Hardware.** Helligkeitssteuerung benötigt Unterstützung durch Display und Treiber. Kamera und Mikrofon hängen von den Windows-Berechtigungen ab. Live-Glas, Vorschauen, Aufnahmerate und Spielmesswerte hängen vom System ab.
