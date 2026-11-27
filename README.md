# NotchDock

NotchDock bringt Medien, Dateien und Schnellzugriffe in eine interaktive Notch am oberen Bildschirmrand. Dazu kommen eine optionale Ersatz-Taskleiste und animierte Fensterwechsel. Das Projekt zielt auf Windows 10 und 11 x64. Der aktuelle Entwicklungsstand wurde unter Windows 11 gebaut und getestet. Die vollständige Hardware-Abnahme steht noch aus.

## Was NotchDock bietet

- **Medien und Songtexte** mit Cover, Wiedergabesteuerung, Fortschritt und synchronisierten Lyrics, sofern Player und Songtextdienst die Daten liefern.
- **Dateiablage und Handy-Transfer** per Drag-and-drop und QR-Code. Dateien lassen sich in beide Richtungen übertragen.
- **Zwischenablage-Verlauf** für Text, Links, Bilder und Dateien, mit Bildvorschau und Wiederherstellen.
- **Desktop-Werkzeuge** mit Widgets, Fokus-Timer, Desktop-Uhr, Schnellsteuerung, Mikrofon-Stummschaltung und Kameravorschau.
- **Launcher und Aufnahme** mit eigenen App-Verknüpfungen, Screenshot, Snip und MP4-Bildschirmaufnahme mit Mauszeiger. Die Aufnahme hat eine Zielrate von 60 FPS.
- **Darstellung und Fensterwechsel** mit Vollfarbe oder Live-Glas, optionaler Ersatz-Taskleiste, Standard-Alt+Tab oder sieben wählbaren Animationen sowie einer Spielleiste für randlose Vollbildfenster.

## Installation und Start

Starte die bereitgestellte `NotchDock-Setup-<Version>-x64.exe`. Setup installiert pro Windows-Benutzer ohne Administratorrechte. Standardmäßig verwendet es `%LOCALAPPDATA%\Programs\NotchDock`. Startmenü, Desktop-Verknüpfung und Autostart sind einzeln wählbar. Die Setup-Version enthält die statische MSVC-Laufzeit in `NotchDock.exe`.

Setup setzt x64 und mindestens Windows 10 Version 1809 voraus. Bei Windows 10/11 N muss Windows Media Foundation vorhanden sein. Ein Entwickler-Build ohne statische Laufzeit kann das x64-Redistributable benötigen. [Media Feature Pack](https://support.microsoft.com/en-us/windows/experience/platform-variants/media-feature-pack-list-for-windows-n-editions) · [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)

Updates werden über die neue Setup-Datei installiert. Zum Entfernen verwende **Installierte Apps** in Windows. Setup und Deinstallation schließen NotchDock regulär und warten bis zu 30 Sekunden auf App und Recovery-Helfer. Bleibt einer aktiv, wird der Vorgang abgebrochen. Die Deinstallation entfernt den zu dieser Installation gehörenden Autostart-Eintrag.

Beim normalen Start übernimmt NotchDock die Haupt-Taskleiste. Für einen ersten Test mit der Windows-Taskleiste starte NotchDock mit `--no-taskbar`. Beende eine bereits laufende Instanz zuvor regulär. Beim Beenden wird die Windows-Taskleiste wieder eingeblendet. Ein Helfer übernimmt die Wiederherstellung bei einem Absturz des Hauptprozesses.

Standardmäßig öffnet sich die Notch beim Darüberfahren oder mit **Strg+Alt+N**. **Strg+Alt+M** schaltet das Mikrofon stumm oder wieder an. Die Kürzel lassen sich in den Einstellungen ändern.

## Aus dem Quellcode bauen

Du benötigst Git, CMake ab 3.21, Visual Studio 2022 Build Tools mit **Desktopentwicklung mit C++**, MSVC v143 für x64/x86 und das Windows 11 SDK 10.0.26100 mit C++/WinRT-Headern. Die Befehle laufen in der Developer PowerShell aus der Repository-Wurzel.

```powershell
Set-Location './NotchDock'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
& .\build\Release\NotchDock.exe --no-taskbar
```

Für die Ersatz-Taskleiste starte die EXE anschließend ohne `--no-taskbar`. Für Entwicklung, Architektur und Abnahme findest du weitere Details in der [Projektübergabe](AGENTS.md) und im [Testplan](NotchDock/TESTPLAN.md).

## Setup-EXE bauen und abnehmen

Installiere Inno Setup 6.3 oder neuer. Das PowerShell-Skript läuft aus der Repository-Wurzel und findet `ISCC.exe` in den Standardpfaden oder über `-IsccPath`. Für wiederholbare Releases dieselben Versionen von MSVC, SDK, CMake und Inno Setup verwenden. Vor einer kommerziellen Veröffentlichung die Inno-Setup-Lizenz prüfen. [Inno Setup herunterladen](https://jrsoftware.org/isdl.php) · [Kommerzielle Lizenz](https://jrsoftware.org/inno-setup/purchase)

```powershell
.\scripts\build_installer.ps1
```

Das Skript baut x64 Release aus einem frischen Verzeichnis, verifiziert die PE-Architektur und prüft die Importe auf dynamische MSVC-/UCRT-Abhängigkeiten. Es packt `NotchDock.exe` und erzeugt `dist\NotchDock-Setup-<Version>-x64.exe`. Die Version stammt aus der Produktversion der EXE. Der Ausgabe-Hash dient der Integritätsprüfung des konkreten Builds. Mit `-KeepBuild` bleiben Release- und Staging-Dateien für die Prüfung erhalten.

Optional die Setup-Datei mit einem Authenticode-Zertifikat und RFC-3161-Zeitstempel signieren. `<RFC3161-URL>` durch den Zeitstempeldienst des Zertifikatsanbieters ersetzen.

```powershell
signtool sign /a /fd SHA256 /tr "<RFC3161-URL>" /td SHA256 .\dist\NotchDock-Setup-0.1.0.0-x64.exe
signtool verify /pa /v .\dist\NotchDock-Setup-0.1.0.0-x64.exe
```

Für einen signierten Payload die App-EXE vor dem Inno-Setup-Lauf signieren. Den veröffentlichten SHA-256-Hash nach der Signatur neu ermitteln.

- **Neuinstallation.** Auf sauberen Windows-10- und Windows-11-x64-Systemen im Standardkonto ohne separat installiertes VC++-Redistributable prüfen. Programmstart, Verknüpfungen und Autostart bei der nächsten Anmeldung testen.
- **Update.** Mit laufender Notch und ersetzter Taskleiste installieren. Prüfen, ob NotchDock regulär endet und die Windows-Taskleiste wieder sichtbar wird, bevor die EXE ausgetauscht wird. Bei blockierter Anwendung muss Setup abbrechen.
- **Deinstallation.** Mit aktivem Autostart und laufender Notch deinstallieren. Prüfen, ob die Windows-Taskleiste zurückkehrt und Programmdateien, Verknüpfungen sowie der zur Installation gehörende Autostart-Eintrag entfernt werden.

## GitHub-Release veröffentlichen

Setze die vierteilige Produktversion in `NotchDock/src/app.rc` und pushe den Commit auf `main`. Erstelle den passenden Tag auf diesem Commit, zum Beispiel für Version 0.1.0.0.

```powershell
git tag -a v0.1.0.0 -m "NotchDock 0.1.0.0"
git push origin refs/tags/v0.1.0.0
```

Der Workflow **Publish NotchDock installer** baut den getaggten Stand und hängt genau eine Setup-EXE an das Release. GitHub erzeugt seine Quellcode-Archive separat. Für einen manuellen Lauf unter **Actions → Run workflow** den vorhandenen Tag eingeben. Tag und Produktversion müssen übereinstimmen.

## Netzwerk, Daten und Geräte

- **Handy-Transfer.** Öffne **Ablage → Handy-Transfer**, scanne den QR-Code und gib am Handy den sechsstelligen Code von der Notch ein. Ein gekoppelter Browser kann fünf Minuten lang Dateien senden und empfangen. Die Verbindung verwendet unverschlüsseltes HTTP im lokalen Netz. Nutze dafür ein vertrauenswürdiges Netz. Unter **Einstellungen → System → Empfangsordner für Handy-Dateien** kannst du das Ziel für die nächste Freigabe wählen. Standardmäßig ist es `NotchDock` im Windows-Download-Ordner. Der Zielordner kann synchronisiert sein. Kann Windows die Herkunftsmarkierung nicht speichern, wird der Upload verworfen.
- **Songtexte.** Der geöffnete Songtextbereich fragt bei LRCLIB über HTTPS nach Titel und Interpret. Songtexte hängen von einem passenden Treffer ab.
- **Lokale Daten.** Dateiablage und Zwischenablage-Verlauf sind sitzungsgebunden. Aufnahmen liegen im Windows-Ordner **Videos** unter `IslandOverlay`. Fehlerprotokolle liegen unter `%LOCALAPPDATA%\NotchDock\Diagnostics`. Sie erfassen feste Ereignisnamen und Fehlercodes ohne Clipboard-Daten, URLs oder Sitzungstokens.
- **Hardware.** Helligkeitssteuerung benötigt Unterstützung durch Display und Treiber. Kamera und Mikrofon hängen von den Windows-Berechtigungen ab. Live-Glas, Vorschauen, Aufnahmerate und Spielmesswerte hängen vom System ab.
