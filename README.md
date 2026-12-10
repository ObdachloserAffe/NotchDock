# NotchDock

NotchDock bündelt Medien, Dateien und Schnellzugriffe in einer interaktiven Leiste am oberen Bildschirmrand. Auf Wunsch übernimmt es auch die Haupt-Taskleiste. Für **Windows 10 ab Version 1809 und Windows 11 (x64)**.

## Was NotchDock bietet

- **Medien** mit Albumcover, Wiedergabesteuerung, Spulen und synchronisierten Songtexten, sofern verfügbar.
- **Dateiablage und Handy-Transfer** per Drag-and-drop und QR-Code. Dateien lassen sich in beide Richtungen übertragen.
- **Controller** mit Zeichenfläche und Trackpad für iPad und iPhone im lokalen Netz.
- **Zwischenablage-Verlauf** für Texte, Links, Bilder und Dateien mit Vorschau und Wiederherstellung.
- **Desktop-Werkzeuge** mit Widgets, Fokus-Timer, Uhr, Schnellsteuerung, Mikrofon-Stummschaltung und Kameravorschau.
- **Launcher und Aufnahme** mit eigenen App-Verknüpfungen, Screenshots, Ausschnitten und MP4-Bildschirmaufnahme mit Mauszeiger.
- **Darstellung und Fensterwechsel** mit Vollfarbe oder Live-Glas, optionaler Ersatz-Taskleiste, wählbaren Alt+Tab-Animationen und einer Spielleiste für randloses Vollbild.

Wochentag und Monat der Desktop-Uhr sind immer englisch. Optional nutzt der Wochentag der Desktop-Uhr die Systemschrift **Anurati Pro** oder **Anurati**. Fehlt sie, findest du unter **Einstellungen → Desktop-Uhr** die Schaltflächen **Schrift beziehen** und **Schriftarten öffnen**. Anurati Pro ist kostenpflichtig und wird separat installiert. Sobald Windows die Schriftänderung meldet, wechseln Anzeige und Uhr ohne Neustart. [Website von Emmeran Richard](https://troisieme-type.com/anurati-pro)

## Screenshots

Screenshots folgen.

## Installation und Start

1. Lade die Datei `NotchDock-Setup-<Version>-x64.exe` herunter und führe sie aus. Startmenü-Verknüpfung, Desktop-Verknüpfung und Autostart sind optional. [NotchDock herunterladen](https://github.com/ObdachloserAffe/NotchDock/releases/latest)
2. Starte NotchDock über die gewählte Verknüpfung oder öffne `NotchDock.exe` im Installationsordner. Standardmäßig liegt er unter `%LOCALAPPDATA%\Programs\NotchDock`.
3. Fahre über die Notch oder öffne sie mit **Strg+Alt+N**. **Esc** schließt eine per Tastenkürzel geöffnete Notch. **Strg+Alt+M** schaltet das Mikrofon stumm oder wieder an. Die Tastenkürzel lassen sich in den Einstellungen ändern.

Beim normalen Start übernimmt NotchDock die Haupt-Taskleiste. Beim Beenden kehrt die Windows-Taskleiste zurück. Wenn du sie beim Start behalten möchtest, beende NotchDock und füge im Feld **Ziel** einer Verknüpfung hinter dem EXE-Pfad ein Leerzeichen und `--no-taskbar` hinzu. Starte die App dann über diese Verknüpfung.

Der Startknopf in der NotchDock-Taskleiste und die Windows-Taste öffnen das Standard-Windows-Startmenü.

Der kleine Pfeil rechts in der Ersatz-Taskleiste öffnet den Windows-Infobereich für ausgeblendete Symbole. Ist das Flyout nicht verfügbar, zeigt NotchDock einen kurzen Hinweis.

Die Einstellungen öffnen sich fest zentriert auf dem Hauptmonitor. Schließen geht über **×** oder **Esc**. Beim Bearbeiten eines Tastenkürzels bricht **Esc** zuerst die Eingabe ab.

Für ein **Update** führst du das neuere Setup aus. Zum **Deinstallieren** öffnest du in den Windows-Einstellungen die App-Liste und wählst bei **NotchDock** die Option **Deinstallieren**. Der zugehörige Autostart-Eintrag wird dabei entfernt. Auf Wunsch kannst du die gespeicherten Einstellungen, angehefteten Apps, Launcher-Verknüpfungen und gekoppelten Geräte ebenfalls löschen.

## Netzwerk, Songtexte und Geräte

Im eigenen Tab **Controller** auf **Controller koppeln** klicken, den QR-Code öffnen und die Zertifikatdetails wie beim Transfer vergleichen. Für die Vollbildansicht die Seite vor dem Koppeln zum Home-Bildschirm hinzufügen und von dort öffnen. Danach den achtstelligen Code eingeben und am PC **PC steuern** bestätigen. Sobald das Gerät verbunden ist, klappt die Notch ein. Die Verbindung bleibt beim Wechseln der Tabs aktiv. Mit **Trennen** am PC oder Mobilgerät wird die Sitzung beendet. Eine neue Sitzung braucht einen neuen QR-Link. Stiftdruck und Neigung werden im Browser erfasst. Windows erhält Mauseingaben.

Im **Trackpad** bewegt ein Finger den Zeiger, ein kurzes Tippen klickt, und zwei Finger scrollen horizontal oder vertikal. Unter **DPI** lässt sich die Zeigergeschwindigkeit einstellen. Der Browser merkt sich den Wert für dieselbe PC-Adresse und denselben Port.

- **Handy-Transfer.** Öffne **Ablage → Handy-Transfer** und scanne den neuen QR-Code. Im normalen Modus verwendet die erste Kopplung einen sechsstelligen Code. Eine gemerkte Browser-Kopplung kann diese Eingabe später überspringen. In öffentlichen oder unbekannten Netzen fragt NotchDock standardmäßig nach. Eine einmalige Freigabe startet den strengen Modus mit achtstelliger PIN, Bestätigung am PC und genau einer Datei. Unter **Einstellungen → Transfer-Schutz** kannst du öffentliche Netze immer sperren oder den strengen Modus auch zu Hause einschalten. Empfangene Dateien landen im Unterordner **Eingang** deines Zielordners, standardmäßig in `Downloads\NotchDock\Eingang`. **Eingangsordner öffnen** öffnet den konfigurierten Ordner direkt aus dem QR-Popup. Ausführbare und skriptfähige Dateitypen sind standardmäßig gesperrt.
- **Zertifikat prüfen.** Jede Freigabe nutzt HTTPS mit einem eigenen Zertifikat. Öffne am Handy die Zertifikatdetails des Browsers. Vergleiche vor der PIN-Eingabe die **ersten 12 Hex-Zeichen des SHA-256-Fingerabdrucks** mit der Anzeige im QR-Popup. Leerzeichen und Doppelpunkte kannst du ignorieren. Brich ab, wenn die Details fehlen oder die Zeichen abweichen. Wenn sie übereinstimmen, kannst du die Zertifikatwarnung bestätigen, sofern dein Browser das erlaubt. Unterwegs empfiehlt sich ein eigener Handy-Hotspot.
- **Grenzen der Freigabe.** Andere Geräte im Netz können die Sitzung blockieren. Daraus entsteht kein Zugriff. **Geräte merken** eignet sich nur für vertrauenswürdige Netze. Das Token liegt im Browser in der Origin `https://IP:Port` und wäre für einen fremden Server unter derselben Origin lesbar, wenn du dessen Seite zulässt. Die Dateitypsperre erfasst nur die Erweiterungen auf ihrer Sperrliste.
- **Songtexte.** Beim Öffnen der Songtextansicht fragt NotchDock Titel und Interpret beim Onlinedienst LRCLIB ab. Treffer und fehlende Treffer bleiben für die laufende App-Sitzung im Speicher.
- **Geräte.** Die Helligkeitssteuerung hängt von Bildschirm und Treiber ab. Kamera und Mikrofon benötigen die entsprechenden Windows-Berechtigungen. Bei Windows 10/11 N kann das Media Feature Pack nötig sein. [Media Feature Pack](https://support.microsoft.com/en-us/windows/experience/platform-variants/media-feature-pack-list-for-windows-n-editions)
- **Aufnahmen.** MP4-Dateien findest du im Windows-Ordner **Videos** im Unterordner `IslandOverlay`. Die erreichbare Bildrate hängt vom System ab.

## Lizenz

NotchDock ist kostenlos und steht unter der [MIT-Lizenz](LICENSE).
