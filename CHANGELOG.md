# Changelog

Alle nennenswerten Änderungen an NotchDock werden hier dokumentiert. Das Format folgt [Keep a Changelog](https://keepachangelog.com/de/1.1.0/).

## [Unreleased]

## [0.1.6.0] - 2026-12-09

### Added

- NotchDock-Symbol im Windows-Infobereich mit Zugriff auf Notch, Einstellungen und reguläres Beenden.
- Nativer Windows-Infobereich-Überlauf per Pfeil in der Ersatz-Taskleiste.
- Mausrad in Ablage, Zwischenablage und Gerätelisten, Songtext-Session-Cache und direkter Zugang zum Handy-Eingangsordner mit Empfangsmeldung.
- Optionale Registry-Bereinigung bei der Deinstallation sowie Unit-Tests und SHA-256-Prüfsumme im Release-Workflow.

### Changed

- Neues cyan-violettes ND-Icon für App und Installer. Steuerungs-Tab ohne Platzhalter für Nachtlicht und Fokus.

### Fixed

- Zertifikatsprüfung vor der Handy-Kopplung, robustere Taskleisten-Recovery und Z-Reihenfolge der Desktop-Uhr sowie begrenzte Fenstergrößen bei hoher DPI.
- Aufnahmefehler behalten Teilaufnahmen bei und Geräte-Laufzeiten lassen sich separat diagnostizieren.

## [0.1.5.0] - 2026-12-07

### Changed

- Songtexte scrollen mit und heben Wörter anhand vorhandener Wortmarken oder geschätzter Zeitpunkte hervor.
- Die mobile Transferseite und das QR-Popup der Notch wurden überarbeitet.

### Fixed

- Die ausgeklappte Notch bleibt beim ersten Öffnen lesbar, während das passende Glasbild geladen wird.
- Albumcover werden bei verzögerter Bereitstellung erneut geladen. Die Desktop-Uhr bleibt hinter normalen Fenstern.
- Unbekannte Netze verwenden dieselbe Transfer-Richtlinie wie öffentliche Netze. Abgelehnte Browser-Zertifikate belasten den Handshake-Zähler nicht. Zählbare Fehler laufen einzeln nach 30 Sekunden ab.
- Die Upload-Sperrliste enthält weitere aktive Windows- und Office-Dateitypen.

## [0.1.4.0] - 2026-12-04

### Changed

- Desktop-Uhr im Mond-Stil mit weit gesperrtem Wochentag, zentriertem Datum und 12-Stunden-Zeit. Lokal installiertes Anurati wird optional verwendet.
- Glas-Hintergründe mit weicherem Filter rekonstruiert. Die Einstellungen erhalten einen helleren Lichtsaum, einen weichen Außenschatten und eine etwas dichtere Seitenleiste.

- Live-Glas für Notch, Taskleiste und Einstellungen mit klarerem Hintergrund, stärkerer Randlinse und gerichtetem Lichtsaum überarbeitet.

- Das Einstellungsfenster bleibt mittig auf dem Hauptmonitor. Der Glas-Hintergrund aktualisiert sich dort weiterhin live.

### Removed

- Eigenes Startmenü aus der App entfernt. Startknopf und Windows-Taste öffnen das Standard-Windows-Startmenü.

### Added

- NotchDock und der Installer verwenden ein eigenes App-Symbol.
- Öffentliche und unbekannte Netze benötigen standardmäßig Zustimmung am PC. Der strenge Modus verwendet eine achtstellige PIN und endet nach einer Datei oder zwei Minuten. Handy-Uploads landen im Unterordner **Eingang** und filtern standardmäßig ausführbare und skriptfähige Dateitypen.
- Der Handy-Transfer verwendet HTTPS mit eigenem Zertifikat pro Sitzung. Die Notch zeigt Fingerabdruck und vollständigen kopierbaren QR-Link.

- Der Handy-Transfer kann Geräte nach Zustimmung im Browser und am PC merken. Weitere Sitzungen verwenden einen neuen QR-Code und rotieren das Geräte-Token. Die Geräte lassen sich in den Einstellungen verwalten.
- Die Wochentage der Desktop-Uhr verwenden eine kräftigere geometrische Strichschrift mit flachen Enden und sichtbaren Stencil-Lücken.
- Die Desktop-Uhr zeigt Wochentag und Monat immer auf Englisch. Die eigene geometrische Strichschrift verwendet Linien, Kreisbögen und abgestimmte Buchstabenabstände.
- Die Desktop-Uhr bietet bei fehlender Anurati-Schrift Links zur Website des Autors und zu den Windows-Schriftarten. Schriftänderungen aktualisieren Status und Uhr ohne Neustart, sobald Windows sie meldet.

- Lizenz hinzugefügt. NotchDock steht unter der MIT-Lizenz.

- Windows-Build und Unit-Tests in GitHub Actions.

### Security

- Die Handy-Kopplung vergleicht den PIN ohne vorzeitigen Abbruch bei einzelnen falschen Ziffern.
- Der Transfer-Server weist fehlerhafte, doppelte und zu große HTTP-Header sowie unzulässige Pfade zurück.

## [0.1.3.0] - 2026-11-30

### Added

- Der Handy-Transfer verwendet HTTPS mit eigenem Zertifikat pro Sitzung. Die Notch zeigt Fingerabdruck und vollständigen kopierbaren QR-Link.

- Optionales NotchDock-Startmenü mit App-Suche, angehefteten Apps und Energieaktionen.

### Changed

- Das Startmenü übernimmt die gewählte Farbpalette und Oberfläche und öffnet sich mittig über der Taskleiste.

[Unreleased]: https://github.com/ObdachloserAffe/NotchDock/compare/v0.1.4.0...HEAD
[0.1.4.0]: https://github.com/ObdachloserAffe/NotchDock/compare/v0.1.3.0...v0.1.4.0
[0.1.3.0]: https://github.com/ObdachloserAffe/NotchDock/releases/tag/v0.1.3.0
