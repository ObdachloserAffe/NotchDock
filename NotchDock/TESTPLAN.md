# NotchDock · Abnahme auf Windows 10 und 11

Stand 9. Dezember 2026 · Produktversion 0.1.6.0

Pro Testlauf OS-Build, EXE-Version, Monitorauflösung, Skalierung und Hauptmonitor notieren. Den Release-Build ohne Debugger starten. Für Fehlermeldungen bei Bedarf die Debug-Ausgabe mit einem Monitor für `OutputDebugStringW` erfassen. RAM und CPU anschließend ohne Debug-Ausgabe-Monitor messen.

## Build und Start

- [ ] Mit VS 2022 Build Tools (MSVC v143, Windows SDK mit C++/WinRT-Headern) und CMake ≥ 3.21 konfigurieren und bauen. Eine noch laufende ältere NotchDock-Instanz vor dem Start beenden, damit Strg+Alt+N frei ist.

  ```powershell
  cmake -S . -B build -G "Visual Studio 17 2022" -A x64
  cmake --build build --config Release
  .\build\Release\NotchDock.exe
  ```

- [ ] Beim Start bleibt das bisherige Fenster aktiv. Die kompakte schwarze Notch sitzt oben mittig. Kein Taskleisteneintrag.
- [ ] Zweite Instanz mit und ohne --no-taskbar starten. Sie beendet sich ohne eigenes Fenster. Die erste Instanz reagiert weiterhin auf den Hotkey.

## Hover und Eingabe

- [ ] Bei maximiertem Browser zehnmal zügig über die Notch streichen. Sie bleibt eingeklappt.
- [ ] Zeiger ruhig über der Mitte halten. Aufklappen beginnt nach ungefähr 350 ms. Danach den Zeiger entfernen. Die Notch klappt sanft zu. Bei Bedarf mit einer zeitgestempelten Aufnahme oder Zeitstempeln in `track()` und `WM_MOUSEHOVER` prüfen.
- [ ] In eine vollständig transparente Ecke der Fensterfläche klicken. Der Klick erreicht das darunterliegende Fenster. Ein Klick auf die sichtbare Notch lässt den Fokus im bisher aktiven Fenster.

## Hotkey, Esc und Fokus

- [ ] Im Editor tippen, Strg+Alt+N drücken. Die Notch klappt auf, der helle Rahmen zeigt den Vordergrund an. Esc klappt zu. Weitere Eingaben landen wieder im Editor.
- [ ] Strg+Alt+N gedrückt halten. Die Notch schaltet nur einmal pro Betätigung. Erneutes Drücken klappt sie zu.
- [ ] Per Hotkey öffnen, per Alt+Tab zu einer dritten App wechseln, per Hotkey zuklappen. Die dritte App behält den Fokus.
- [ ] In einer temporären Diagnosekopie den Aufruf `SetForegroundWindow(target)` in `requestForeground()` durch `FALSE` ersetzen. Die Notch bleibt ohne hellen Rahmen aufgeklappt. Esc bleibt bei der aktiven App. Der globale Hotkey klappt die Notch zu. Die Debug-Ausgabe meldet die verweigerte Aktivierung. Ohne reproduzierten Fehler diesen Fall als offen markieren.
- [ ] Für einen separaten Diagnoselauf in einer temporären Kopie nur den Aufruf in der Zeile mit „restore“ durch `report(L"Simulated restore refusal", ERROR_ACCESS_DENIED)` ersetzen. Die Notch gibt den Vordergrund beim Aus- und Wiederanzeigen ab und erscheint wieder eingeklappt. Die nächste Tastatureingabe erreicht ein anderes Fenster. Die Debug-Ausgabe enthält die simulierte Verweigerung. Für alle übrigen Tests die Originalversion verwenden.

## Zwei Monitore und DPI

- [ ] Monitore auf 100 % und 150 % stellen. Den Hauptmonitor bei laufender App in beide Richtungen wechseln, einmal eingeklappt und einmal aufgeklappt. Danach den Hauptmonitor abziehen. Die Notch folgt dem jeweils aktuellen Hauptmonitor.
- [ ] Kompakt bei 100 %: 156 × 32 px, bei 150 %: 234 × 48 px. Aufgeklappt: 460 × 174 px bzw. 690 × 261 px. Die Form **Notch** sitzt bündig am oberen Rand. Die Form **Insel** hat 8 bzw. 12 px Abstand. Maße einschließlich transparentem Rand prüfen.
- [ ] Skalierung des aktuellen Hauptmonitors bei laufender App ändern. Nach dem Wechsel stimmen Position, Schärfe und Hover-Fläche. Der Rahmen bleibt 1 physischer Pixel breit.

## RAM und Leerlauf-CPU

- [ ] Release ohne Debugger starten, 30 s warten und die Notch eingeklappt lassen. Maus außerhalb der Notch. 60 s messen, nach 20 Auf-/Zuklappzyklen erneut 60 s messen. Auf beiden Windows-Versionen durchführen.
- [ ] Privaten Working Set (z. B. Leistungsüberwachung, Prozessindikator `Working Set - Private`) und `Private Bytes` getrennt erfassen. Die Prozessinstanz über die PID zuordnen. Ziel für privaten Working Set: ungefähr 34 MB. Einheit notieren, z. B. 34 MB = 34.000.000 Byte. Werte vor und nach den Zyklen vergleichen.
- [ ] WPR mit erhöhten Rechten öffnen und das Profil **CPU Usage** für das ruhige Intervall aufzeichnen. In WPA **CPU Usage (Precise)** öffnen, auf `NotchDock.exe` bzw. deren PID filtern und nur das 60-s-Intervall auswerten. CPU-Zeit und wiederkehrende Thread-Aktivität protokollieren. Soll: keine periodischen Timer-Wakeups oder Render-Aufrufe im Leerlauf. Die gerundete Task-Manager-Anzeige separat als Schnellcheck erfassen.
- [ ] Ergebnis pro Lauf festhalten: OS / Skalierung / PID / privater Working Set (vorher, nachher) / Private Bytes (vorher, nachher) / CPU-Zeit / wiederkehrende Aktivität / Auffälligkeiten.

## Milestone 2 · Windows-Mediensteuerung

- [ ] Eine App mit Windows-Mediensitzung starten und einen Titel abspielen. Eingeklappt erscheinen links das Cover und rechts vier animierte, abgerundete Balken oder Pixelsäulen. Beim Pausieren bleibt das Cover sichtbar. Die vier Kreise (**Balken**) oder Quadrate (**Pixel**) stehen still. NotchDock bei bereits pausiertem Titel starten und prüfen, dass das Cover auch dann erscheint. Titel wechseln, Wiedergabe fortsetzen und die Medien-App schließen. Ohne verfügbare Sitzung erscheint die ruhige Notch.
- [ ] Per Hover und per Strg+Alt+N öffnen. Titel und Interpret stimmen mit der aktuellen Sitzung überein. Das Cover erscheint nach dem Öffnen. Beim schnellen Wechsel zwischen zwei Titeln oder Sitzungen darf kein Cover des vorherigen Titels erscheinen. Einen langen Titel und einen Titel ohne Cover prüfen.
- [ ] Musiknote und Ordner oben anklicken und prüfen, dass der jeweilige Tab markiert ist. Bei gültiger Timeline zeigen die Zeitanzeigen unten die verstrichene und verbleibende Zeit und folgen der Vorschau beim Ziehen. Ohne aktive Wiedergabe bleibt der Ordner-Tab erreichbar.
- [ ] Bei einem Titel mit LRCLIB-Zeitmarken **Songtext** anklicken. Die aktuelle Zeile folgt der Wiedergabe, bleibt beim Pausieren stehen und wechselt beim Spulen. Titel wechseln und prüfen, dass ein verspätetes Ergebnis des vorherigen Titels nicht angezeigt wird. Ohne synchronisierten Treffer muss eine verständliche Meldung erscheinen.
- [ ] In einer zweiten Medien-App die Wiedergabe starten und die aktuelle Windows-Mediensitzung wechseln. Prüfen, dass Titel, Interpret, Cover, Fortschritt und Befehle zu dieser Sitzung gehören.
- [ ] Editor oder Browser aktiv lassen, per Hover öffnen und die angebotenen Buttons **Zurück**, **Play/Pause** und **Weiter** anklicken. Aktion im Player prüfen und direkt danach im ursprünglichen Fenster tippen. Unterstützt die Sitzung einen Befehl nicht, bleibt der Button ohne Wirkung. Hotkey und Esc gemäß den Fokus-Tests oben erneut prüfen.
- [ ] Einen Titel mit gültiger Timeline und Seek-Unterstützung abspielen. Der Balken läuft nur aufgeklappt mit und bleibt beim Pausieren stehen. Auf eine Zielposition klicken und den Balken mit gedrückter Maustaste ziehen. Die Vorschau folgt dem Zeiger und beim Loslassen springt der Player zur gewählten Position. Der Editor oder Browser bleibt aktiv. Den Test bei 100 % und 150 % Skalierung wiederholen.
- [ ] Eine Session ohne gültige Timeline öffnen. Der Balken bleibt verborgen. Liefert die Sitzung eine Timeline ohne Seek-Unterstützung, bleibt der Balken sichtbar und reagiert nicht auf Klicks.
- [ ] Im Musik-Tab den Lautstärkebalken anklicken und ziehen. Die Lautstärke des Standard-Ausgabegeräts folgt dem Regler. Das Lautsprechersymbol schaltet stumm und wieder laut. Externe Lautstärkeänderungen und einen Wechsel des Standard-Ausgabegeräts bei offenem Musik-Tab prüfen. Der Editor behält bei passiv geöffneter Notch den Fokus.
- [ ] Die 60-s-CPU-Aufzeichnung aus dem vorigen Abschnitt eingeklappt ohne Wiedergabe, eingeklappt mit laufender Wiedergabe und aufgeklappt mit pausierter Wiedergabe wiederholen. Der kompakte Indikator darf nur während laufender Wiedergabe alle 50 ms aktualisieren. Beim Einklappen endet der Fortschrittstimer sofort. Aufgeklappt bei laufender Wiedergabe mit gültiger Timeline läuft das Fortschrittsupdate im 250-ms-Takt.

## Milestone 3 · Dateiablage

- [ ] Mehrere lokale Dateien aus dem Explorer auf die eingeklappte Notch ziehen. Nach kurzem Verweilen klappt die Notch auf und zeigt die Ablagevorschau. Nach dem Fallenlassen Dateizähler, Dateinamen und Symbole für Bild, Video, Audio, PDF und ZIP prüfen. Bei mehr als fünf Dateien mit Pfeilen und Mausrad blättern. Mausrad auch im Zwischenablage-Verlauf und in einer längeren Geräteliste prüfen. Eine Datei mit Unicode-Zeichen im Namen einbeziehen.
- [ ] Dieselbe Datei erneut ablegen und auf Duplikate prüfen. Ordner und Drag-Daten ohne Dateipfade ablehnen. Einen Drag mit Esc abbrechen und prüfen, dass der Inhalt gleich bleibt. Eine Datei über eine transparente Ecke ziehen und prüfen, dass dort kein Drop angenommen wird.
- [ ] Die Tabs **Medien** und **Ablage** bei laufender Wiedergabe wechseln. Auf der Ablage darf der Medien-Fortschrittstimer nicht laufen. Beim nächsten Öffnen der Ablage sind die bisherigen Dateien noch da.
- [ ] Eine abgelegte Datei in einen anderen Explorer-Ordner ziehen und eine zweite Datei auf eine Anwendung ziehen, die Dateidrops akzeptiert. Die Zieldatei bzw. das Öffnen in der Anwendung prüfen. Der Quellpfad und der Ablageeintrag bleiben erhalten. Einen Ausgangs-Drag mit Esc abbrechen.
- [ ] Eine Quelldatei außerhalb der Notch verschieben oder löschen. Beim erneuten Öffnen der Ablage erscheint **Fehlt**. Eine fehlende Datei lässt sich nicht herausziehen, aber mit **×** aus der Ablage entfernen. **Leeren** entfernt alle Einträge. In beiden Fällen bleiben die vorhandenen Quelldateien auf dem Datenträger. Nach einem Neustart ist die Ablage leer.
- [ ] Im aktiven Editor oder Browser per Hover öffnen. Die Tabs wechseln, einen Eintrag entfernen und die Ablage leeren. Danach direkt im ursprünglichen Fenster tippen. Fokus, Hit-Flächen und Drag-and-Drop bei 100 % und 150 % prüfen.
- [ ] Zwei Testdateien in die Ablage legen und **Handy-Transfer** wählen. Die Ablage bleibt sichtbar, der QR-Code erscheint in der Karte rechts. Den Code bei 100 % und 150 % vom Smartphone im selben lokalen Netz scannen. Vor der Kopplung darf die Seite keine Dateinamen anzeigen und direkte Downloads und Uploads müssen verweigert werden. Den sechsstelligen Code aus der Notch eingeben. Danach zeigt die Seite die freigegebenen Dateien. Inhalt und Dateinamen inklusive Unicode nach dem Download prüfen.
- [ ] Handy-Transfer bei leerer Ablage öffnen. Im Handy-Browser über **An PC senden** zwei Dateien auswählen, darunter eine mit Unicode-Dateiname. Inhalt unter **Downloads\NotchDock\Eingang** vergleichen und beide Einträge in der Ablage prüfen. Dieselbe Datei erneut senden, ursprüngliche Datei bleibt erhalten. Bei abgebrochener Übertragung darf kein Eintrag erscheinen.
- [ ] Auf einem echten Handy im privaten WLAN den ersten QR-Code scannen, **Dieses Gerät merken** wählen und die PIN eingeben. Am PC einmal ablehnen und prüfen, dass der Transfer freigegeben wird, aber kein Gerät gespeichert ist. In einer neuen Sitzung am PC bestätigen. Unter **Einstellungen → Handy-Transfer** müssen Gerätekategorie und letztes Nutzungsdatum erscheinen.
- [ ] Freigabe schließen und erneut starten. Bei gleicher PC-IP denselben Port und einen anderen QR-Pfad prüfen. Im selben Browser scannen und ohne PIN verbinden. Die Notch meldet den Gerätenamen mit **verbunden**. **Trennen** beendet Download und Upload. Mit automatischer Zulassung aus muss die Notch die Verbindung bestätigen, bevor Dateinamen oder Downloads sichtbar werden.
- [ ] In einem isolierten Test-WLAN die Rotation über Browser-Entwicklertools prüfen, ohne Token im Protokoll festzuhalten. Nach erfolgreicher Geräteverbindung muss die nächste Freigabe das alte Token ablehnen und das neue akzeptieren. In einer eigenen Sitzung fünf ungültige, korrekt geformte Geräte-Token/PIN-Versuche mischen und danach auch mit gültiger PIN eine Sperre erwarten.
- [ ] Bei ausgeschaltetem Merken und anschließend nach **Vergessen** erneut scannen. Zunächst werden Einträge ignoriert und bleiben in der Liste, danach muss das alte Token auch bei wieder eingeschaltetem Merken abgelehnt werden. **Alle vergessen** leert die Liste. Port vor Sitzungsstart belegen und prüfen, dass sich QR-Origin und gespeicherter Port ändern und die PIN-Kopplung weiterhin funktioniert.
- [ ] Bei 100 % / 150 % in Glas und Vollfarbe **Handy-Transfer** mit Strg+Tab erreichen, per Tab/Umschalt+Tab durch die Schalter und Einträge wechseln und mit Enter oder Leertaste auslösen. Fokus und letzte Zeile auch bei zehn Geräten prüfen.
- [ ] In iPhone/Safari und Android/Chrome den HTTPS-QR scannen, vor der PIN-Eingabe die ersten 12 Hex-Zeichen des SHA-256-Fingerabdrucks mit der Notch vergleichen und prüfen, ob der Browser nach der Warnung fortfahren lässt. Mit PIN und bekanntem Gerät koppeln, je eine kleine und eine Datei über 50 MiB in beide Richtungen übertragen, fünf falsche PINs und den Ablauf nach fünf Minuten prüfen. Den alten HTTP-Link aufrufen und nur den HTTPS-Hinweis erwarten. In einem lokalen Wireshark-Mitschnitt dürfen PIN, Cookie, Dateiinhalt und Geräte-Token nicht als Klartext sichtbar sein.
- [ ] **PC am iPhone-Hotspot (172.20.10.x):** Bei zusätzlich aktiven VPN- oder VM-Adaptern eine Freigabe öffnen. Die URL muss die IPv4-Adresse des PCs im Hotspot enthalten. QR einmal auf dem Hotspot-iPhone und einmal auf einem zweiten Gerät im Hotspot öffnen. Wenn der Hotspot den Zugriff zwischen Geräten sperrt, das als Netzgrenze protokollieren. Den Hotspot während der Sitzung wechseln und prüfen, dass die Freigabe endet und die Notch eine neue Freigabe verlangt. Zusätzlich prüfen, dass SAN, QR und der kopierte Link dieselbe IP verwenden. Den kopierten Link im Browser einfügen. Bei explizitem HTTP-Aufruf desselben Ziels muss nur der HTTPS-Hinweis mit IP und Port erscheinen. Bei Eingabe ohne Schema kann der Browser zuerst selbst HTTPS versuchen.
- [ ] Einen eigenen Hotspot in Windows als **Öffentlich** einstufen. Standardmäßig erscheinen Sperre, Abbrechen und der Link zu Windows-Netzwerkeinstellungen. **Trotzdem erlauben** startet nur diese Freigabe im strengen Modus. Am Handy kommen achtstellige PIN und PC-Bestätigung hinzu. Festhalten, ob das Ablehnen den Dateizugriff verhindert, ein zweiter Peer abgewiesen wird, ein bekanntes Gerät erneut die PIN braucht und die Freigabe nach genau einer Datei endet. Beim nächsten Start erneut Zustimmung erwarten.
- [ ] Im Heim-WLAN oder nach dem manuellen Markieren des eigenen Hotspots als privat muss **Auto** den normalen Modus verwenden. Öffentliches Netz mit Client-Isolation separat testen. Die Firewall-Einstellungen bleiben unverändert. Während einer Freigabe Netzwerkprofil wechseln und das Schließen des Listeners prüfen. Bei abweichendem Zertifikat-Fingerabdruck die Browserfreigabe abbrechen.
- [ ] Im strengen und normalen Standardmodus die Uploads `foto.jpg.exe`, `DATEI.CMD.`, `datei.txt:evil.exe` und eine unschädliche PNG probieren. Prüfen, dass nur die PNG im Unterordner **Eingang** ankommt und `Zone.Identifier` hat. Die Option **Alle Dateitypen erlauben** gilt nur im normalen Modus. Mit Tab und Umschalt+Tab bei 100 % und 150 % in Glas und Vollfarbe die Transfer-Dialoge und **Transfer-Schutz** bedienen.
- [ ] Den Kopplungscode fünfmal falsch eingeben. Die Notch zeigt die Sperre. Nach Neuöffnen muss ein bisheriges Browser-Cookie ungültig sein. Ein zweiter Browser ohne Cookie erhält keinen Zugriff.
- [ ] Nach Empfang den Stream Zone.Identifier mit ZoneId=3 prüfen. Auf einem Ziel ohne alternative Datenströme muss der Upload mit einer verständlichen Meldung fehlschlagen. Die Datei darf weder in der Ablage erscheinen noch im Zielordner veröffentlicht oder automatisch geöffnet werden.
- [ ] **Fertig** oder **×** wählen und die Seite erneut aufrufen. Die Verbindung endet ebenfalls nach fünf Minuten oder beim Beenden von NotchDock. Ohne lesbare Dateien oder lokales IPv4 zeigt die Notch eine Fehlermeldung.
- [ ] Bei sichtbarer QR-Karte zu Explorer oder ChatGPT wechseln. Die kompakte oder ausgefahrene Notch bleibt vor dem jeweils aktiven Fenster, das weiterhin den Tastaturfokus hat.
- [ ] Die 60-s-CPU-Aufzeichnung mit gefüllter, aufgeklappter Ablage und nach dem Einklappen wiederholen. Ohne Eingabe oder Drag dürfen keine periodischen Shelf-Timer oder Render-Aufrufe auftreten. Nach einem abgebrochenen Drag prüfen, dass auch der Timer zum Öffnen beim Darüberziehen beendet ist.

## Taskleiste · Ersatzmodus

- [ ] Kurz über einem laufenden App-Icon bleiben, bis die Fensterminiatur erscheint. Auf die Miniatur wechseln. Das echte Quellfenster wird vorübergehend vor anderen Fenstern eingeblendet und behält seine Größe. Der Tastaturfokus bleibt unverändert. Beim Wegfahren wird die vorherige Fensterreihenfolge wiederhergestellt. Bei Klick auf die Miniatur wird das Quellfenster aktiviert. Ein geschlossenes, angeheftetes Programm hat keine Fenstervorschau.
- [ ] Ein animiertes Fenster minimieren und über seine Miniatur fahren. Für die große Vorschau wird das Fenster vorübergehend ohne Fokuswechsel wiederhergestellt. Prüfen, dass wechselnde Bilder ankommen und das Fenster beim Wegfahren wieder minimiert ist. Bei Klick auf die Miniatur bleibt das Fenster geöffnet.
- [ ] Ein Video in einem Browser starten und pausieren, der es bei Windows als Mediensitzung meldet. Die Taskleistenvorschau öffnen und den Wiedergabe-/Pause-Knopf rechts neben dem App-Namen testen. Bei gleichzeitig laufender Musik aus einer anderen App darf deren Wiedergabe unverändert bleiben. Ohne eindeutig zuordenbare Sitzung erscheint kein Medienknopf.
- [ ] Bei laufendem Video das Browserfenster vollständig verdecken. Auf dem Taskleisten-Icon bleiben und prüfen, ob die kleine Vorschau neue Videobilder zeigt, während der Browser hinten bleibt. Beim Verlassen der Vorschau muss die Fensteraufnahme enden. Den Fall separat mit Firefox prüfen.

- [ ] Auf Uhrzeit oder Datum in der NotchDock-Taskleiste klicken. Der Windows-Kalender öffnet sich. Erneut klicken und prüfen, dass sich die Ansicht schließt.

- [ ] Eine laufende NotchDock-Instanz vor dem manuellen Test regulär beenden. Die Testversion ohne Parameter starten. Die schwarze Leiste liegt mittig am unteren Rand des Hauptmonitors und die dortige Windows-Taskleiste wird ausgeblendet. Mit `--no-taskbar` erscheint nur die obere Notch.

  ```powershell
  cmake -S . -B build -G "Visual Studio 17 2022" -A x64
  cmake --build build --config Release
  .\build\Release\NotchDock.exe
  ```

- [ ] Das Startsymbol und das Reglersymbol anklicken. Das native Startmenü und auf Windows 11 die Schnelleinstellungen bzw. auf Windows 10 das Info-Center öffnen sich. Die drei Linien und Griffe des Reglersymbols bei 100 % und 150 % auf klare Kanten prüfen. Uhr und Datum entsprechen den lokalen Einstellungen.
- [ ] Die Windows-Taste einzeln drücken und **Win+E** prüfen. Das Standard-Windows-Startmenü und der Explorer öffnen sich. Bei einem Upgrade mit früher aktiviertem NotchDock-Startmenü müssen Startknopf und Windows-Taste ebenfalls das Standardmenü öffnen.
- [ ] Das Symbol neben den Schnelleinstellungen bei LAN, WLAN und ohne physische Verbindung prüfen. Das Symbol muss ohne Neustart wechseln und bleibt auch bei aktivem VPN der physischen Verbindung zugeordnet.
- [ ] Das Netzwerksymbol anklicken. Die Windows-Liste der verfügbaren WLAN-Netze öffnet sich. Schließen und prüfen, dass die bestehende Verbindung bestehen bleibt.
- [ ] Das weiße Startsymbol zeigt vier quadratische Felder. Hintergrund, Hover und Aktivmarkierung sind neutral schwarz, grau oder weiß. Microsoft Store öffnen und das Store-Symbol prüfen. Falls das Windows-Symbol nicht zwischengespeichert ist, erscheint eine Einkaufstasche.
- [ ] Mindestens zehn App-Fenster öffnen. Bei Überlauf über die kleinen Seitwärts-Pfeile blättern. Ein ungepinntes Programm schließen und die Taskleiste über den Pfeil ausklappen. Das geschlossene Programm bleibt verborgen.
- [ ] Ein geöffnetes Programm rechts anklicken, **An Taskleiste anheften** wählen und das Fenster schließen. Der Pfeil zeigt die angeheftete App zusätzlich zu den offenen Fenstern. Beim Einklappen verschwindet sie. Ein Klick auf die ausgeklappte Verknüpfung startet die App. Solange sie offen ist, erscheint ihr Fenster ohne zusätzliche Verknüpfung. Nach einem Neustart die Verknüpfung erneut ausklappen und per Rechtsklick lösen.
- [ ] Das Symbol eines inaktiven Fensters anklicken. Das Fenster kommt nach vorne und die weiße Aktivmarkierung erscheint. Dasselbe Symbol erneut anklicken. Das Fenster wird minimiert und ein weiterer Klick stellt es wieder her. Ein Fenster ohne eigenes Symbol mit dem Anfangsbuchstaben als Ersatz prüfen.
- [ ] Das Symbol eines offenen Programmfensters rechts anklicken und **Fenster schließen** wählen. Ein zweites Fenster desselben Programms bleibt offen. Bei ungespeicherten Änderungen muss die Anwendung ihren normalen Speicherdialog anzeigen können.
- [ ] Die Leiste mit der Maus überfahren, während der Editor aktiv ist. Der Fokus bleibt im Editor. Ein Klick auf einen Fenstereintrag wechselt zum ausgewählten Fenster. Obere Notch, Medien und Dateiablage erneut prüfen.
- [ ] Hauptmonitor und Skalierung bei laufender Leiste wechseln. Bei 100 % und 150 % prüfen, dass die Leiste bündig am unteren Bildschirmrand sitzt und die Symbole scharf bleiben. Nach regulärem Beenden erscheint die ursprüngliche Windows-Taskleiste wieder. Den Test mit einem erzwungenen Ende ausschließlich des Hauptprozesses wiederholen und prüfen, dass der Wiederherstellungsprozess die Windows-Taskleiste wieder einblendet.
- [ ] In einem Testbuild das Bereitschaftssignal im Recovery-Helfer unterdrücken. Native Taskleiste und Arbeitsfläche dürfen auch nach Ablauf der Startfrist nicht verändert sein. Die Notch bleibt nutzbar.
- [ ] Im Leerlauf die CPU-Aktivität prüfen. Der Uhrentimer darf einmal pro Minute aufwachen. Änderungen der Fensterliste werden durch Windows-Ereignisse ausgelöst.
## Zwischenablage

- [ ] Nach dem Start nacheinander einen Unicode-Text, einen HTTP-Link, zwei unterschiedliche Screenshots und mehrere Explorer-Dateien kopieren. In der ausgefahrenen Notch das Klemmbrett öffnen und Reihenfolge, Vorschauen sowie die Filter prüfen. Die Screenshots müssen sich anhand der farbigen Miniatur und der Bildmaße unterscheiden lassen.
- [ ] Eine ältere Karte anklicken und den Inhalt mit Strg+V im passenden Ziel einfügen. Die Karte darf dadurch kein Duplikat erzeugen. Bild und Dateiliste ebenfalls wiederherstellen und in Paint bzw. Explorer einfügen.
- [ ] Mehr als drei Einträge in einem Filter erfassen und mit den Pfeilen blättern. Mit **Leeren** den NotchDock-Verlauf löschen. Der aktuelle Windows-Zwischenablageinhalt bleibt einfügbar. Nach einem Neustart darf nur der aktuelle Inhalt wieder angezeigt werden.
- [ ] Einen Eintrag aus einer App kopieren, die ihn vom Windows-Zwischenablageverlauf ausschließt. Der Eintrag darf in der Notch nicht erscheinen. Den Tab im passiven Modus bedienen und danach direkt im zuvor aktiven Editor tippen.
## Desktop-Widgets

- [ ] Den Widgets-Tab öffnen und eine Kachel aus der Notch auf einen freien Desktopbereich ziehen. Die Kachel bleibt auch in der Notch erreichbar. Die Desktop-Kachel verschieben und mit **×** schließen.
- [ ] Mehrere verschiedene Kacheln gleichzeitig ablegen. Die Position auf einem zweiten Monitor mit anderer Skalierung prüfen. Ein reguläres Programm in den Vordergrund holen und prüfen, dass es die Desktop-Kachel überdecken kann.
- [ ] Den Fokus-Timer auf dem Desktop starten und seinen Zustand in der Notch prüfen. In der Notch pausieren und am Desktop zurücksetzen. Ohne sichtbare Widget-Kachel oder geöffneten Widgets-Tab darf die periodische Messung aufhören.
## Steuerung

- [ ] In der ausgefahrenen Notch das Reglersymbol öffnen. Die vertikale Lautstärke durch Klicken und Ziehen regeln. **Stumm** zweimal anklicken und Tonstatus mit den Windows-Schnelleinstellungen vergleichen. Den Fokus im zuvor aktiven Editor prüfen.
- [ ] Helligkeit am Hauptmonitor einstellen. Den Regler ziehen und mit gedrückter Maustaste kurz an einer neuen Position halten. Balken und Displayhelligkeit reagieren bereits vor dem Loslassen. Internes Display mit Windows-WMI und DDC/CI-fähigen externen Monitor getrennt prüfen. Ohne kompatiblen Monitor zeigt die Kachel einen Strich.
- [ ] WLAN und Bluetooth auf einem Testgerät aus- und wieder einschalten. Der Status muss die tatsächliche Änderung spiegeln. Ohne Hardware oder bei verweigerter Berechtigung muss die Kachel den entsprechenden Zustand anzeigen.
- [ ] Einen installierten Energieplan anklicken und den aktiven Plan in Windows vergleichen. Fehlende Energiepläne bleiben ausgegraut. Nachtlicht und Fokus erscheinen im Steuerungs-Tab nicht. Mit einem Akku den Ladezustand beim Ein- und Ausstecken prüfen.
## Launcher

- [ ] Den Launcher über das Punktesymbol öffnen. **Screenshot** speichert eine Bildschirmaufnahme. **Snip** öffnet die Windows-Bereichsauswahl. **Record** startet die Aufnahme des Hauptmonitors direkt. Die kompakte Notch zeigt REC. Während der Aufnahme den Mauszeiger bewegen und auf eine andere Zeigerform wechseln. Über **Stopp** und **Aufnahmeordner** die MP4 öffnen und sichtbaren Zeiger sowie die Aufnahme mit Zielrate 60 FPS prüfen.
- [ ] Über **+** Spotify oder Minecraft Launcher auswählen, sofern im Windows-Startmenü vorhanden. Alternativ eine vorhandene EXE oder Verknüpfung auswählen. Den belegten Platz anklicken und Zielstart prüfen. Nach einem Neustart muss der Eintrag erhalten bleiben.
- [ ] Spotify aus dem Startmenü und eine klassische Windows-Verknüpfung wie Discord prüfen. Beide Plätze zeigen das von Windows gelieferte App-Symbol. Bei entfernten Zielen darf ein neutrales Ersatzsymbol erscheinen.
- [ ] Einen belegten Platz rechts anklicken und ersetzen oder entfernen. Die übrigen Plätze dürfen sich nicht verändern.
## Audio und Kamera

- [ ] Über das Kopfhörer-Symbol den Audio-und-Kamera-Tab öffnen. Ein Ausgabe- und ein Eingabegerät auswählen. Bei laufender Wiedergabe bzw. beim Sprechen müssen die zugehörigen Pegelbalken reagieren. Die Auswahl in der Notch verändert keine Windows-Standardgeräte.
- [ ] Den großen Mikrofonknopf zweimal betätigen. Windows meldet das gewählte Mikrofon stumm und dann wieder aktiv. Während der Stummschaltung fällt sein Pegel in der Notch auf null.
- [ ] Bei eingeklappter Notch und aktivem Editor **Strg+Alt+M** zweimal drücken. Das ausgewählte oder standardmäßige Mikrofon wechselt zwischen stumm und aktiv. Den Hotkey gedrückt halten und prüfen, dass er pro Betätigung nur einmal auslöst. Der Editor behält den Fokus.
- [ ] Eine Kamera auswählen und **Vorschau** öffnen. Beim Schließen der Vorschau, Wechsel des Tabs oder Einklappen muss die Kamera freigegeben werden. Mit belegter Kamera und ohne Kamera die Statusanzeige prüfen.
## Darstellung

- [ ] Unter **System → Spielleiste** einschalten. Eine randlose Vollbildanwendung auf dem gewünschten Monitor in den Vordergrund holen. Die Spielleiste erscheint oben und nimmt keinen Fokus an. Beim Wechsel in den Fenstermodus, beim Alt-Tab und beim Ausschalten verschwindet sie. CPU, GPU, RAM, Downloadrate und Uhrzeit prüfen. FPS mit einem DXGI-Spiel und verfügbaren ETW-Rechten prüfen. Fehlende Messdaten müssen als Strich erscheinen.
- [ ] In **Tastenkürzel** die Notch- und Mikrofon-Kombinationen ändern. Neue Kombinationen aus einem anderen Fenster auslösen, einen belegten Hotkey testen, mit Esc abbrechen und die Auswahl nach einem Neustart prüfen.
- [ ] In **Desktop-Uhr** die Uhr einschalten. Ohne Anurati steht dort **Schrift: Standard** und der Wochentag erscheint als Vektorschrift. Bei 100 % und 150 % in **Vollfarbe** und **Glas** den Hinweis und die Beschriftung der beiden Schaltflächen auf abgeschnittenen Text prüfen. Mit **Tab** und **Umschalt+Tab** den sichtbaren Fokus wechseln. Mit **Enter** oder **Leertaste** auslösen und prüfen, dass **Schrift beziehen** nur die Autorenseite im Browser und **Schriftarten öffnen** die Windows-Schriftarten öffnet.
- [ ] Anurati bzw. das kostenpflichtige Anurati Pro fehlt zunächst. Die Schrift separat beschaffen und mit Windows installieren, während NotchDock und die Desktop-Uhr-Seite geöffnet bleiben. Nach der Windows-Schriftmeldung muss der Status ohne Neustart auf **Schrift: Anurati (installiert)** wechseln, die Hilfe verschwinden und die Uhr den Wochentag neu zeichnen. Fehlende Buchstaben müssen im Fallback sichtbar bleiben.
- [ ] Bei 100 % und 150 % auf hellem und dunklem Desktop prüfen, dass der gesperrte Wochentag, das Datum im Format `4 DECEMBER, 2026.` (auch bei deutscher Windows-Region) und die Uhrzeit im Format `- 9:05 PM -` zentriert und vollständig sichtbar sind. Alle sieben englischen Wochentage mit dem optionalen Vorschaublatt bei 100 % und 150 % auf hellem und dunklem Grund prüfen. Flache und runde Linienenden vergleichen. Beim Wechsel des Hauptmonitors muss die Uhr mitwandern.
- [ ] Zwei Fenster über die Desktop-Uhr bewegen und zwischen ihnen wechseln. Beide verdecken die Uhr unabhängig vom Fokus. Uhr beim Minutenwechsel beobachten und danach ausblenden. Beim Ausblenden darf der Uhren-Timer nicht weiterlaufen.

- [ ] Zahnrad neben dem Kopfhörer-Symbol anklicken. Das Einstellungsfenster öffnet sich separat und lässt sich verschieben, mit **×** schließen und über das Zahnrad erneut öffnen.
- [ ] Form und Farbfläche wechseln. Die Notch übernimmt Position und Farben sofort. Bei laufender Musik **Pixel** und **Balken** in der kompakten Ansicht sowie **Albumfarben** und **Schlicht** im geöffneten Musik-Tab vergleichen. Nach Neustart bleiben die Optionen erhalten.
- [ ] Die Farbfläche wechseln und prüfen, dass sich Notch, Einstellungsfenster und Taskleiste direkt umfärben.
- [ ] Unter **Oberfläche** zwischen **Vollfarbe** und **Glas** wechseln. In Glas scheinen Fenster oder Wallpaper durch. Die Ecken außerhalb der Notch sind vollständig transparent, eingeklappt wie ausgeklappt. Tab-Symbole vor dunklem und hellem Hintergrund auf Lesbarkeit prüfen. Albumfarben, Fokusverhalten und Auswahl nach Neustart prüfen.
- [ ] Ein Fenster mit kontrastreichen Linien hinter **Insel** und **Notch** verschieben. In **Glas** laufen die Linien weichgezeichnet mit und biegen sich am Rand. Cover und Steuerung bleiben scharf. Nach dem Wechsel zu **Vollfarbe** stoppt die Hintergrundaufnahme.
- [ ] Einstellungen bei 100 %, 150 % und 200 % öffnen, auch auf 1366 × 768. Das Fenster sitzt mittig in der Arbeitsfläche des Hauptmonitors. Auch bei zwei Monitoren mit unterschiedlicher Skalierung bleibt es beim Umstellen des Hauptmonitors und bei einer DPI-Änderung zentriert. Ziehen am Kopfbereich, **Alt+Leertaste → Verschieben**, **Win+Pfeiltasten** und Snap dürfen die Position oder Größe nicht ändern.
- [ ] Ein Video hinter den Einstellungen abspielen. In **Glas** aktualisiert sich der weichgezeichnete Ausschnitt, in **Vollfarbe** bleibt die Fläche deckend. Einstellungen abwechselnd über **×** und **Esc** schließen und den Fokus im vorher aktiven Fenster prüfen. Nach einem ersten Durchlauf mindestens 20-mal öffnen und schließen und die Handle- und GDI-Zahlen der Hauptinstanz vergleichen.
- [ ] Musik mit einem mehrfarbigen Cover öffnen. In **Albumfarben** sind in beiden Formen horizontale, weichgezeichnete Farbflächen zu sehen. Titel und Steuerung bleiben lesbar. Beim Titelwechsel wechseln die Coverfarben, bei **Schlicht** und ohne Cover erscheint die gewählte Farbfläche.

## Alt+Tab

- [ ] Unter **System > Alt+Tab-Animation** alle acht Modi wählen. Standard zeigt den Windows-Fensterwechsel. Die sieben Animationen beim schnellen Wechsel in beide Richtungen prüfen. Beim Fächer sollen sich die Seitenkarten sichtbar auffächern, beim Würfel sollen die Flächen an der gemeinsamen Kante drehen. Bei Fade-Scale auch Ausblenden per Alt-Loslassen und Esc prüfen. Die Auswahl bleibt nach Neustart erhalten. Eine Installation mit dem alten Einstellungsschlüssel `WindowSwitcher` startet im Standardmodus.
- [ ] In beiden eigenen Modi Alt gedrückt halten und mehrfach Tab drücken. Umschalt+Alt+Tab läuft rückwärts. Esc bricht ab, Alt loslassen aktiviert das gewählte Fenster. Auch ein minimiertes Fenster auswählen und auf Wiederherstellung prüfen.
- [ ] Die Animation bei mehreren Monitoren und 150 % Skalierung prüfen. Die Vorschau erscheint auf dem Monitor des aktiven Fensters. Nach dem Wechsel auf Standard oder nach Beenden übernimmt Windows wieder Alt+Tab.

## Wiederherstellung und asynchrone Gerätezugriffe

- [ ] In einer separaten Testkopie zwei aufeinanderfolgende Laufzeitfehler in redraw() simulieren. Die App, NotchDock-Taskleiste und eine laufende Aufnahme bleiben aktiv. Die Notch zeichnet sich nach den verzögerten Versuchen neu. Bei Glas ist die Notch zunächst deckend. Ein Layout- oder Darstellungswechsel versucht wieder Glas.
- [ ] Während einer Live-Vorschau das Quellfenster maximieren, wiederherstellen und erneut vergrößern. Das bewegte Bild soll nach der Größenänderung ohne erneuten Hover weiterlaufen.
- [ ] Die Kameravorschau schnell mehrmals öffnen und schließen oder das Gerät wechseln. Die letzte Auswahl soll sichtbar werden. Nach dem Schließen dürfen keine alten Kamerabilder mehr eintreffen.
- [ ] Mit nur einem geeigneten Anwendungsfenster Alt+Tab in einem eigenen Modus testen. Windows übernimmt das Kürzel. Bei mehreren Fenstern das aktuell vorgeschlagene Fenster vor dem Loslassen von Alt schließen. Der Umschalter verwendet ein verbleibendes geeignetes Fenster oder schließt sich ohne Fokuswechsel.
- [ ] Helligkeit auf einem langsamen DDC/CI-Display schnell verändern. Die Oberfläche muss weiterhin reagieren und der zuletzt gewählte Wert wird übernommen. Während eines blockierten Handy-Uploads die Freigabe schließen. Die Karte muss sofort bedienbar bleiben und die Verbindung sich beenden.

## Songtext-Retry, Clipboard-Worker und Diagnose

- [ ] Den HTTPS-Abruf mit einem vorübergehenden Verbindungsfehler und einer HTTP-429-Antwort prüfen. Für denselben Titel folgt ein begrenzter Neuversuch. Bei Retry-After darf der nächste Request erst nach der angegebenen Pause stattfinden. Nach ausgeschöpften Versuchen **Erneut versuchen** anklicken.
- [ ] Ein großes Bild und einen anderen Inhalt während der Dekodierung kopieren. Die Notch muss weiterhin auf Eingaben reagieren. Einträge und Miniaturen müssen nach Fertigstellung sichtbar sein. Ein während des Leeren-Vorgangs ausstehender Eintrag darf den Verlauf nicht wieder befüllen.
- [ ] Fehler in Songtext-, Transfer- und Grafikpfaden auslösen und das lokale Diagnoseverzeichnis prüfen. UTC-Zeit, Modul, Ereignisname, Code-Typ und numerischen Code prüfen. Bei Laufzeitmessungen zusätzlich elapsed_ms und slow prüfen. Größenlimit und eine automatische Rotation prüfen.

- [ ] Im QR-Popup **Eingangsordner öffnen** mit Standardziel und eigenem Ziel prüfen. Einen Upload abschließen und die kurze Empfangsmeldung in der Notch prüfen.
- [ ] Zwei Songs abwechseln und einen Song ohne LRCLIB-Treffer wiederholen. Innerhalb derselben App-Sitzung müssen Treffer und fehlende Treffer aus dem Cache kommen. Ein vorübergehender Netzwerkfehler muss erneut abrufbar bleiben.
