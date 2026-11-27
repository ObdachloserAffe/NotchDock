# NotchDock · Projektübergabe für Codex

Stand vom 24. November 2026. Auf einem neuen Rechner genügt als Einstieg die Anweisung „Lies AGENTS.md und arbeite auf diesem Stand weiter.“ Lies anschließend die zum Auftrag passenden Quelldateien und Prüfschritte. Diese Übergabe hält den Funktionsstand fest. Der Quellcode ist maßgeblich für technische Details.

## Projekt und Arbeitsweise

NotchDock ist eine native Windows-Desktop-App mit einer interaktiven Notch am oberen Rand und einer optionalen Ersatz-Taskleiste am unteren Rand. Die Notch bündelt Medien, Dateien, Zwischenablage, Widgets, Schnellsteuerung, Launcher und Audio/Kamera. Dazu kommen Desktop-Uhr, lokale Dateiübertragung ans Handy und eine Spielleiste. Die App ist für Windows 10 und 11 gedacht. Der aktuelle Build und die jüngsten Funktionstests liefen unter Windows 11. Die vollständige Abnahme auf beiden Windows-Versionen steht aus.

- Produktname und Release-Datei heißen **NotchDock** und `NotchDock.exe`. Die früheren Namen waren IslandOverlay und Komma. Der CMake-Targetname, einige Win32-Fensterklassen und die Registry-Pfade verwenden aus Kompatibilitätsgründen weiterhin IslandOverlay. Der Windows-Autostart verwendet intern den Wertnamen `Komma`.
- Git-Wurzel ist der Ordner mit dieser Datei. CMake-Projekt und Quellen liegen in [IslandOverlay-Milestone1/IslandOverlay](IslandOverlay-Milestone1/IslandOverlay). Der Ordnername spiegelt die Herkunft des Projekts wider. Der aktuelle Projektstand umfasst deutlich mehr als Milestone 1.
- Den vorhandenen C++20-/Win32-Stack beibehalten. Die App verwendet Direct2D, DirectWrite, WIC, COM/OLE, C++/WinRT und Windows-System-APIs. Es gibt keine externen Bibliotheken zum Installieren.
- Die passive Notch und Taskleiste arbeiten ohne Aktivierung beim Darüberfahren. Globale Tastenkürzel, Dialoge und gezieltes Aktivieren eines Fensters sind eigene Eingabepfade. Bei Änderungen Fokus, DPI, Monitorwechsel, Timer-Lebensdauer und Ressourcenfreigabe mitprüfen.
- Für Regressionstests [TESTPLAN.md](IslandOverlay-Milestone1/IslandOverlay/TESTPLAN.md) nutzen. Einige ältere Sollangaben stammen aus früheren Milestones. Dazu gehören die Graphit-Vorgabe und der 125-ms-Takt des kompakten Visualizers. Aktuell ist Schwarz der Standard, während der Wiedergabe läuft der kompakte Visualizer mit 50 ms und ein belegtes Kürzel verhindert den App-Start nicht. Pro Windows-Sitzung läuft nur eine Instanz. Der Taskleisten-Helfer hält den Instanzschutz bei einem Absturz bis zur Wiederherstellung.

## Aktueller Funktionsstand

| Bereich | Implementiert und zu beachten |
| --- | --- |
| Notch und Insel | Bündige Notch oder schwebende Insel am oberen Rand des Hauptmonitors. Kompakte und ausgeklappte Ansicht, Hover nach ungefähr 350 ms, `Strg+Alt+N` und `Esc`, Vektor-Icons, Per-Monitor-DPI. |
| Medien | Windows-Mediensitzungen über GSMTC, Play/Pause und Titelsprung, asynchrones Cover, Fortschritt und Scrubbing bei unterstützter Timeline. Kompakt bleiben bei Pause Cover und vier ruhende Punkte oder Pixel sichtbar. Bei Wiedergabe animieren sich die Balken bzw. Pixel. Die Lautstärke steuert das Windows-Standard-Ausgabegerät. |
| Cover und Songtexte | Wahl zwischen schlichtem Musikhintergrund und weichgezeichneten horizontalen Coverfarben. Der Songtextbereich nutzt synchronisierte LRCLIB-Zeilen, sofern ein passender Treffer verfügbar ist. |
| Dateiablage | Lokales OLE-Drag-and-drop in beide Richtungen. Dateipfade werden für die laufende Sitzung gehalten. Einträge lassen sich entfernen, fehlende Quellen werden markiert und Quelldateien bleiben beim Leeren erhalten. |
| Ans Handy senden | QR-Code mit befristetem Link zu einem lokalen IPv4-HTTP-Server. Im selben Netz kann das Handy Dateien aus der Ablage herunterladen und eigene Dateien hochladen. Eingehende Dateien werden in Downloads\NotchDock gespeichert und der Ablage hinzugefügt. Die Freigabe lässt sich auch bei leerer Ablage öffnen. Die Sitzung endet beim Schließen, beim Programmende oder nach fünf Minuten. |
| Taskleiste | NotchDock blendet die native Haupt-Taskleiste aus und blendet sie beim Beenden wieder ein. Ein Hilfsprozess übernimmt die Wiederherstellung nach unerwartetem Ende. Eingeklappt sind nur offene Fenster sichtbar. Der Pfeil zeigt zusätzlich selbst angeheftete Apps. Per Rechtsklick lassen sich Fenster schließen und Apps anheften oder lösen. Anheftungen bleiben unter `HKCU\Software\IslandOverlay\Taskbar` gespeichert. Start, Schnelleinstellungen, WLAN-Liste und Kalender verwenden Windows-Oberflächen. |
| Zwischenablage | Sitzungsverlauf für Text, Links, Bilder und Dateilisten mit Filtern, Bildminiaturen und Wiederherstellen. Der Verlauf bleibt lokal im Speicher. Windows-Markierungen zum Ausschluss aus dem Verlauf werden berücksichtigt. |
| Widgets und Desktop-Uhr | Widget-Kacheln lassen sich aus der Notch auf den Desktop ziehen und bleiben im Tab verfügbar. Der Fokus-Timer hat einen gemeinsamen Zustand. Die separate Desktop-Uhr zeigt groß den Wochentag sowie Datum und Uhrzeit. Sie lässt sich in den Einstellungen einblenden. |
| Schnellsteuerung | Systemlautstärke, Stumm, Helligkeit, WLAN, Bluetooth, Stromstatus und verfügbare Energiepläne. Helligkeit reagiert bereits beim Ziehen, sofern Display und Treiber WMI oder DDC/CI unterstützen. Nachtlicht und Fokus sind derzeit nicht direkt bedienbar. |
| Launcher | Screenshot, Windows-Snip, direkte Bildschirmaufnahme als MP4 mit sichtbarem Mauszeiger und Zielrate 60 FPS. Gespeicherte Launcher-Plätze für Apps und Verknüpfungen nutzen nach Möglichkeit die echten Windows-App-Symbole. Die tatsächlich erreichte Aufnahmerate hängt vom Gerät ab. |
| Audio und Kamera | Ausgabe-, Eingabe- und Kameraauswahl, Pegelbalken für Ausgabe und Mikrofon, Mikrofon-Stummschaltung und Kameravorschau. Die Auswahl ändert die Windows-Standardgeräte nicht. Standard-Hotkey für das Mikrofon ist `Strg+Alt+M`. |
| Einstellungen | Separate Einstellungsansicht mit linker Seitenleiste für **Darstellung**, **Tastenkürzel**, **Desktop-Uhr** und **System**. Notch- und Mikrofon-Hotkey sind konfigurierbar. Die Darstellung bietet Form, Grundfarbe und Akzent, Visualizer, Musikhintergrund sowie **Vollfarbe** oder **Glas**. |
| Live-Glas | Notch, Taskleiste und Einstellungen verwenden denselben getönten Lichtverlauf und Lichtsaum. Der tatsächliche Desktop-Ausschnitt hinter jeder Fläche wird verkleinert, weichgezeichnet und an den Rändern verzerrt. Inhalte werden danach scharf darüber gezeichnet. Dafür werden die drei Fenster im Glasmodus bei unterstützten Bildschirmaufnahmen ausgeblendet. Wenn Windows die Aufnahme-Ausnahme verweigert, bleibt die getönte transparente Fläche als Rückfall. Der Modus erhöht die Abtastaktivität. |
| System | Kippschalter für **Autostart**, **Fenster hinter der Taskleiste** und **Spielleiste**. Mit dem zweiten Schalter reicht die Arbeitsfläche auf dem Monitor der ersetzten Taskleiste bis zum unteren Rand. Bereits maximierte Fenster können mitwachsen. Beim Ausschalten oder Beenden wird die ursprüngliche Arbeitsfläche bzw. Einstellung der Windows-Taskleiste wiederhergestellt. |
| Spielleiste | Schmale Leiste am oberen Rand einer aktiven randlosen Vollbildanwendung, ohne Fokuswechsel. Zeigt FPS aus DXGI-Present-Ereignissen, CPU-, GPU- und RAM-Auslastung, Downloadrate und Uhrzeit. GPU-Temperatur erscheint, wenn der Treiber einen Messwert liefert. CPU-Temperatur fehlt. DXGI-Present-Rate ist keine Messung der tatsächlich angezeigten Einzelbilder. Ohne passende ETW-Rechte oder Present-Ereignisse erscheint bei FPS ein Strich. Die Erkennung basiert auf Fenstergrenzen. Auch andere randlose Vollbildanwendungen können die Leiste auslösen. Exklusives Vollbild ist nicht abgenommen. |

## Einstieg in den Quellcode

Alle genannten Dateien liegen relativ zum CMake-Projektordner.

| Datei oder Modul | Aufgabe |
| --- | --- |
| `src/main.cpp` | Win32-Nachrichten, Fenster und Eingaben, Direct2D-Rendering, Tabs, Timer, Z-Reihenfolge und Zusammenspiel der Module. |
| `src/settings.*`, `src/palette.h` | Einstellungen, Seitenleiste und Kippschalter, Registry, Hotkey-Registrierung und Farbpaletten. |
| `src/glass.h`, `src/glass_backdrop.h` | Gemeinsame Farb- und Randverläufe, Hintergrundabtastung, Weichzeichnung, Randverzerrung und Komposition. |
| `src/dock.*` | Ersatz-Taskleiste, Shell-Ereignisse, App-Symbole, Fensterliste, Netzwerk, Reservierung der Arbeitsfläche und Rückstellung über `--recover-taskbar`. |
| `src/media.*`, `src/lyrics.*`, `src/volume.*` | Windows-Mediensteuerung, synchronisierte Texte und Audio-Endpunktlautstärke. |
| `src/shelf.*`, `src/clipboard.*`, `src/phone_share.*`, `src/qr.cpp` | Dateiablage, Zwischenablageverlauf, lokaler Download und QR-Code. |
| `src/widgets.*`, `src/controls.*`, `src/display_brightness.*` | Widget-Zustand und Messwerte, Radio- und Energieoptionen, Displayhelligkeit. |
| `src/launcher.*`, `src/recorder.*`, `src/call_devices.*` | App-Launcher, Bildschirmaufnahme, Audio-Geräte und Kamera. |
| `src/game_strip.*` | Vollbilderkennung, nicht aktivierendes Fenster, DXGI-ETW, Windows-Leistungszähler, GPU-Sensor und Netzwerkrate. |
| `src/app.rc`, `src/app.manifest` | Windows-Dateidetails und DPI-Manifest. |

### Daten und Verbindungen

- Einstellungen und Launcher-Plätze sind benutzerbezogen unter `HKCU\Software\IslandOverlay\Appearance` und `HKCU\Software\IslandOverlay\Launcher` gespeichert. Git oder eine kopierte EXE übertragen diese Werte nicht. Launcher-Verknüpfungen können auf dem anderen Rechner andere Pfade benötigen.
- Der Autostart speichert den vollständigen EXE-Pfad im Windows-Anmelde-Autostart des jeweiligen Benutzers. Nach dem Verschieben der EXE den Autostart am neuen Ort neu setzen. Deaktivierter Autostart wird beim Kopieren und Build nicht automatisch eingeschaltet.
- Zwischenablageverlauf und Dateiablage werden nicht synchronisiert. Aufnahmen liegen lokal im Windows-Ordner **Videos** unter `IslandOverlay`.
- Der Songtextabruf fragt LRCLIB per HTTPS mit Titel und Interpret an. Die Handyfreigabe nutzt das lokale Netz und benötigt gegebenenfalls eine Freigabe in der privaten Windows-Firewall. Es gibt kein Konto, keinen Cloud-Sync und keine Projekt-API-Schlüssel.

## Auf dem anderen Rechner bauen und starten

### Windows-Build

**Entwicklung:** Git und Visual Studio 2022 Build Tools mit der Workload **Desktopentwicklung mit C++**, MSVC v143 für x64/x86, Windows 11 SDK **10.0.26100** mit C++/WinRT-Headern und die **C++-CMake-Tools für Windows** installieren. CMake muss mindestens Version 3.21 haben. Die PowerShell bzw. Developer PowerShell soll `cmake` finden.

Im geklonten Repository ausführen:

```powershell
Set-Location './IslandOverlay-Milestone1/IslandOverlay'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
& .\build\Release\NotchDock.exe
```

Ein bereits laufendes NotchDock regulär schließen, bevor der gleiche EXE-Pfad neu gebaut wird. Die Ersatz-Taskleiste benötigt unter normalen Bedingungen keinen Administratorstart. Zum separaten Test der Notch die App mit `--no-taskbar` starten. Auf dem bisherigen Rechner liegt die vorhandene Release-Datei aktuell in `build-vs2022-album-backdrop/Release/NotchDock.exe` relativ zum CMake-Projektordner. Ein frischer Clone verwendet den oben gezeigten Ordner `build`.

**Nur nutzen:** Die x64-Release-EXE aus dem späteren GitHub-Release in einen festen lokalen Ordner entpacken und starten. Der Build verwendet die dynamische MSVC-Laufzeit. Bei fehlenden Laufzeit-DLLs das Microsoft Visual C++ Redistributable x64 installieren. Die Build Tools werden zum bloßen Starten nicht benötigt.

## GitHub vorbereiten

Das Projekt-Repository auf GitHub ist privat. Melde dich auf dem Zielrechner mit einem GitHub-Konto an, das Zugriff auf NotchDock hat. GitHub-Sichtbarkeit und eine etwaige Lizenz bewusst festlegen, bevor das Projekt öffentlich wird. [NotchDock auf GitHub](https://github.com/ObdachloserAffe/NotchDock)

1. In der lokalen Git-Wurzel die zu übertragenden Dateien gezielt vormerken und den Index prüfen.

   ```powershell
   git add -- AGENTS.md IslandOverlay-Milestone1/IslandOverlay/CMakeLists.txt IslandOverlay-Milestone1/IslandOverlay/TESTPLAN.md IslandOverlay-Milestone1/IslandOverlay/src
   git diff --cached --stat
   git diff --cached --name-only
   ```

2. Vor einem späteren pauschalen `git add` generierte Ordner wie `build/` und `build-*/` sowie lokale IDE-Dateien per `.gitignore` ausschließen. EXE, CMake-Cache, Screenshots, Aufnahmen und lokale Nutzerdaten gehören nicht in den Quellcode-Commit.
3. Für spätere Änderungen nach der Prüfung einen Commit erstellen und den aktuellen Branch pushen.

   ```powershell
   git commit -m "NotchDock aktualisieren"
   git push
   ```

4. Auf dem Hauptrechner mit `git clone https://github.com/ObdachloserAffe/NotchDock.git` klonen. Für die Entwicklung in Codex den geklonten Ordner öffnen und diese Datei lesen lassen. Für die reine Nutzung bei GitHub einen Release zu einem geprüften Commit erstellen und ein ZIP mit der x64-Release-EXE anhängen.

Offizielle Anleitung zur Veröffentlichung eines lokalen Projekts. [GitHub Docs](https://docs.github.com/en/migrations/importing-source-code/using-the-command-line-to-import-source-code/adding-locally-hosted-code-to-github)

## Verifiziert und nächste Schritte

- Letzter x64-Release-Build mit MSVC v143 und SDK 10.0.26100 war erfolgreich. Die Spielleiste wurde mit einem randlosen Vollbild-Testfenster geprüft. Sie erschien, behielt den Fokus beim Testfenster und verschwand nach Wechsel in den Fenstermodus. FPS und Sensorwerte wurden noch nicht in einem echten Spiel abgenommen.
- Autostart-Eintrag wurde über die Oberfläche angelegt und entfernt. Ein echter Windows-Anmeldetest steht aus. Die erweiterte Arbeitsfläche wurde von 1032 auf 1080 Pixel am vorhandenen Monitor geprüft. Ein bereits maximiertes Testfenster wuchs entsprechend mit, und die Arbeitsfläche wurde nach dem Ausschalten zurückgesetzt.
- Der Moduswechsel für Live-Glas wurde an allen drei Fensterarten technisch geprüft. Beim Notch-Renderer wurde die Verarbeitung wechselnder Hintergrundfarben mit einem Testfenster bestätigt. Lesbarkeit, Verzerrungsstärke und CPU-Last für alle drei Fenster sollten auf dem Zielrechner visuell und mit Tests bei unterschiedlichen Skalierungen geprüft werden.
- Auf dem Hauptrechner zuerst einen frischen Clone bauen oder die Release-EXE ausführen. Dann Taskleisten-Wiederherstellung, Hotkeys, Audio-, Kamera- und Helligkeitsgeräte, Glas, Sonderfälle mit mehreren Monitoren und ein echtes Spiel anhand des Testplans prüfen.
- Danach offene Punkte priorisieren. Dazu gehören die CPU-Temperatur aus einer verlässlichen Quelle, bessere Unterscheidung zwischen Spielen und anderen Vollbildfenstern, FPS-Validierung auf echter Hardware, ein aktualisierter Testplan und eine wiederholbare Release-Verpackung. Exklusives Vollbild, exakte angezeigte FPS und universelle Sensorwerte sind derzeit keine zugesagten Funktionen.
