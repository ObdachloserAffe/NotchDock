# Hardware-Abnahme für NotchDock

Pro Gerät, Netz oder Aufnahmeszenario einen Lauf erfassen. Status: **OK**, **Fehler**, **Blockiert** oder **Offen**. Ein blockierter Test zählt nicht als bestanden. Die Sollwerte stehen im [Testplan](TESTPLAN.md).

## Laufdaten

| Feld | Eintrag |
| --- | --- |
| Lauf-ID, Datum | |
| NotchDock-Version, Commit, Setup oder Testbuild | |
| Windows-Edition und OS-Build | |
| CPU, GPU, GPU-Treiber | |
| Monitore, Auflösung, Skalierung, Hauptmonitor | |
| Smartphone-Modell, OS, Browser, PC-Netzprofil | |
| Kamera, Audio-Endpunkte, WMI-/DDC/CI-Monitor und Treiber | |
| Start und Ereigniszeit lokal mit UTC-Offset | |
| Ereigniszeit UTC für Diagnoseabgleich | |

## Smartphone-Transfer, Kamera, Audio und Helligkeit

| ID | Test | Eintragen | Status / Uhrzeit UTC |
| --- | --- | --- | --- |
| T1 | Download und Upload mit echtem Mobilgerät | Browser, Kopplung erfolgt, Dateiname und Bytezahl, Inhaltsvergleich, Ablageeintrag, `ZoneId=3` | |
| T2 | Firewall erlaubt / gezielt blockiert | Netzprofil, konkrete Regeländerung, Beobachtung je Zustand, Regel wiederhergestellt | |
| T3 | Freigabe während Upload schließen | Reaktionszeit der Notch, Browsermeldung, Teil- oder Zieldatei vorhanden, Ablageeintrag, Zugriff mit altem Link | |
| T4 | Upload auf Ziel ohne ADS | Dateisystem, Download-Ordner im Testkonto, Fehlerhinweis, veröffentlichte Datei oder Ablageeintrag | |
| K1 | Kamera schnell öffnen, wechseln und schließen | Reihenfolge, zuletzt gewählte Kamera sichtbar, alte Bilder nach Schließen, Freigabe in anderer App geprüft | |
| A1 | Ausgabe und Mikrofon wechseln, USB-Gerät abziehen, Windows-Standardgerät wechseln | Jeweils Pegel, Mute und Systemlautstärke separat. Sofortige Aktualisierung oder erst nach erneutem Öffnen markieren. | |
| D1 | Externer DDC/CI-Monitor und internes WMI-Display getrennt testen | Pfad, Endwert angefordert und erreicht, Zeit bis zur sichtbaren Reaktion, UI-Hänger beim Ziehen oder Loslassen | |

Beim Firewall-Test die Änderung auf NotchDock und das Testnetz begrenzen. T4 mit einem vorhandenen Ziel ohne ADS und einem Testkonto durchführen. Für T1 bis T4 mit Testdateien arbeiten und QR-Link, PIN sowie Cookie aus dem Protokoll weglassen.

## Bildschirmaufnahme

Jeweils einen separaten Lauf erfassen. Die Referenz mit sichtbarer Bewegung und etwa 60 Sekunden Dauer einmal ohne Zusatzlast und einmal unter CPU-/GPU-Last durchführen. Renderfehler nur in einer separaten Testkopie injizieren.

| ID | Szenario | Status | Auffälligkeit und genaue Ereigniszeit UTC |
| --- | --- | --- | --- |
| R1 | Referenz ohne Zusatzlast | | |
| R2 | Referenz unter CPU-/GPU-Last | | |
| R3 | Zwei Renderfehler während laufender Aufnahme | | |
| R4 | Hauptmonitor ändern oder Aufnahmemonitor abziehen | | |
| R5 | NotchDock während der Aufnahme regulär beenden | | |

**Messblatt je Lauf kopieren**

| Messwert | Eintrag |
| --- | --- |
| Lauf-ID, Szenario, Last und erwarteter Bildausschnitt | |
| Auflösung der fertigen MP4 in Pixeln | |
| Tatsächliche Videodauer in Sekunden | |
| Dekodierbare Video-Framezahl | |
| Effektive FPS = Framezahl ÷ Videodauer | |
| Zeitstempellücken: Anzahl, größte Lücke in ms und Position auffälliger Lücken | |
| Ausgelassene Frames: Schätzwert mit Methode oder „nicht messbar“ | |
| Dateigröße in Byte oder MiB | |
| Finalisierungszeit: ab Stopp oder Schließen bis zur vollständig abspielbaren MP4 | |
| T0 Aufnahmebeginn, T1 Auslöser, T2 Stopp/Schließen, T3 MP4 abspielbar. Jeweils Uhrzeit und UTC-Offset oder UTC. | |
| MP4 vor und nach T1 sowie bis zum Ende abspielbar? Schwarze oder eingefrorene Bilder? | |
| Notch und Taskleiste nach Renderfehler aktiv bzw. native Taskleiste nach Beenden sichtbar? | |
| Messwerkzeug, Modul/Ereignis/Fehlercode aus dem Log, lokale Referenz zur Testdatei | |

Die 60 FPS sind die Zielrate. Für Zeitstempellücken die aufeinanderfolgenden Präsentationszeitstempel der dekodierten Frames vergleichen. Als einheitliche Markierung kann im Test `Delta > 25 ms` dienen, entsprechend dem 1,5-Fachen des nominalen Intervalls von ca. 16,7 ms. Messschwelle im Lauf vermerken. Lücken sind ein Hinweis auf ausgelassene Aufnahmeintervalle. Der Recorder zählt ausgelassene Frames nicht separat. Auch sichtbare Wiederholbilder gesondert festhalten. Die Finalisierungszeit ist hier die von außen gemessene Gesamtzeit inklusive Dateifertigstellung, Wiedergabeprüfung und gegebenenfalls Shutdown.

## Fehler schnell einordnen

| Beobachtung | Erste Prüfung im Code |
| --- | --- |
| Handy erreicht Freigabeseite nicht | [phone_share.cpp](src/phone_share.cpp#L26) bei `localAddress()`. Prüfen, ob die gewählte IPv4-Schnittstelle zum Testnetz passt. Bei Erreichbarkeit erst danach Kopplung, Sitzung und Netzprofil auseinanderhalten. |
| Transfer hängt beim Schließen oder Upload fehlt | [phone_share.cpp](src/phone_share.cpp#L212) bei `requestStop()` für Socket-Abbruch. [Upload-Pfad](src/phone_share.cpp#L282) für Größenlimit, temporäre Datei, ADS und Veröffentlichung. Fehlende Datei auf einem Ziel ohne ADS ist der erwartete Schutzpfad. |
| Alte Kamerabilder, Kamera bleibt belegt | [call_devices.cpp](src/call_devices.cpp#L171) bei `runCamera()` für die serielle Worker-Warteschlange. [stopPreview()](src/call_devices.cpp#L457) für Abbruch und Abmeldung alter Bildnachrichten. |
| Audio-Liste oder Pegel hinterher, falscher Lautstärke-Endpunkt | [call_devices.cpp](src/call_devices.cpp#L343) für Geräteerfassung beim Öffnen sowie Auswahl und Pegel. [volume.cpp](src/volume.cpp#L45) für den Endpunkt-Callback und das Standard-Ausgabegerät. Gerät im Tab und Windows-Standard getrennt protokollieren. |
| Helligkeitsregler hängt oder der Endwert springt | [controls.cpp](src/controls.cpp#L103) für DDC/CI und Worker. [display_brightness.cpp](src/display_brightness.cpp#L127) für das WMI-Setzen am internen Display. Gewünschten Wert, sichtbaren Wert und UI-Reaktion getrennt beurteilen. |
| Aufnahme ruckelt, nach Monitorwechsel ist der Ausschnitt falsch oder nach Stopp fehlt die MP4 | [recorder.cpp](src/recorder.cpp#L178) für Frame-Takt, Präsentationszeitstempel und MP4-Finalisierung. [main.cpp](src/main.cpp#L2508) für die Auswahl des Aufnahmebereichs beim Start, [Displaywechsel](src/main.cpp#L3009) und [Shutdown](src/main.cpp#L3020) für Layout bzw. Stopp. |
| Nur die Notch friert während der Aufnahme kurz ein | [main.cpp](src/main.cpp#L2083) bei `redraw()` für Render-Retry und Solid-Fallback. MP4 an derselben Zeitposition prüfen, um einen UI-Fehler von einem Aufnahmeproblem zu unterscheiden. |

Diagnoseprotokolle liegen unter `%LOCALAPPDATA%\NotchDock\Diagnostics` in `notchdock.log` und gegebenenfalls `notchdock.previous.log`. Das Feld `utc` steht in UTC. Für einen Bugfix-Prompt nur die relevanten Zeilen rund um die Ereigniszeit mit Modul, Ereignisname, Code-Typ und Fehlercode übernehmen.

## Vorlage für einen Bugfix-Prompt

```text
NotchDock <Version/Commit>, Windows <Build>, Hardware/Treiber <…>, Lauf <ID>.
Reproduktion <Schritte und Wiederholrate>.
Erwartet <…>. Beobachtet <…>.
Ereigniszeit UTC <…>. Diagnose <Modul/Ereignis/Code oder kein Eintrag>.
Messwerte oder Vergleichslauf <…>.
Prüfe <Datei/Funktion> und belege den Fix mit <konkretem Regressionstest>.
```
