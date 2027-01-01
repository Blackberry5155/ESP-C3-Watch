# SmartWatch (Waveshare ESP32-S3-Touch-AMOLED-2.06)

Überblick und Einrichtung: [README](../README.md)

Arduino IDE: **ESP32S3 Dev Module**, PSRAM **OPI PSRAM**, Flash Size **16MB**, Partition Scheme **16M Flash (3MB APP/9.9MB FATFS)**, USB CDC On Boot **Enabled**.

## Handy verbinden (Android 13 oder neuer)
Die eigene App in `SmartWatch-App/` ersetzt Gadgetbridge.
1. In Gadgetbridge die Uhr trennen oder Gadgetbridge entfernen.
2. Unter [Releases](https://github.com/Blackberry5155/ESP-C3-Watch/releases) die neuste `SmartWatch-App-….apk` am Handy laden, öffnen und installieren.
3. An der Uhr **Mehr → Handy koppeln** öffnen. In der App **Uhr suchen** antippen, **Bangle.js xxxx** wählen und den Code der Uhr innert 30 Sekunden eingeben. Nicht über die Android-Bluetooth-Einstellungen koppeln.
4. Unter **Einstellungen** der Reihe nach alles erlauben. Sind Mitteilungszugriff oder Bedienungshilfe gesperrt: App-Info → drei Punkte → **Eingeschränkte Einstellungen zulassen**.

### Kopplung
- Die Verbindung ist verschlüsselt. Ohne Kopplung nimmt die Uhr nichts an und zeigt „nicht verbunden“.
- Ist noch kein Gerät gekoppelt, lässt die Uhr es bei eingeschaltetem Display jederzeit zu. Sonst nur, solange **Mehr → Handy koppeln** offen ist (höchstens 3 Minuten). Drei Geräte haben Platz, ein viertes ersetzt das älteste.
- **Alle Kopplungen löschen** steht auf derselben Seite. Danach in der App auf **Neu koppeln** tippen.
- Meldet die App „Die Uhr weist sich nicht aus“, wurde die Kopplung an der Uhr gelöscht, eine ältere Firmware aufgespielt, oder es ist nicht deine Uhr.
- Klappt das Koppeln nicht, **Bangle.js** in den Bluetooth-Einstellungen von Android entfernen und es nochmals versuchen.
- Mit Firmware vor 2.2.0 verbindet sich die App noch ohne Schutz, damit das Update möglich ist, und warnt davor.

Nach einem Neustart des Handys einmal entsperren. Wetter kommt von open-meteo.com; dafür geht der auf etwa einen Kilometer gerundete Standort dorthin.

## Bedienung
- **Apps:** auf dem Zifferblatt zur Seite wischen, dann eine App antippen.
- **Zifferblatt:** überall nach unten wischen. In einer Liste zuerst bis ganz nach oben scrollen.
- **Zurück:** nach rechts wischen.
- Anruf, Tastatur, Aufnahme und Update lassen sich nicht wegwischen, dort die Tasten benutzen.
- Oben rechts steht der Akku (auf dem Zifferblatt links im Ring), links davon ein blauer Punkt, solange etwas ungelesen ist.

Nur die **BOOT-Taste** schaltet das Display ein und aus. Nach der eingestellten Zeit geht es auch von selbst aus. Antippen und Nachrichten schalten es nicht ein, nur ein eingehender Anruf und der Wecker. Beim Ausschalten geht das Display beim Loslassen aus. Unter **Mehr** steht, warum die Uhr zuletzt gestartet ist.

### Schlaf bei dunklem Display
- Sobald das Display aus ist, schläft die Uhr und trennt Bluetooth. BOOT weckt sie sofort, das Handy ist nach einigen Sekunden wieder verbunden, am schnellsten bei geöffneter App. Verlauf, Timer und Schritte laufen weiter.
- Alle 5 Minuten verbindet sie sich kurz und vibriert, wenn es neue Nachrichten gibt.
- **Ruhezeit** (Handy-App unter **Anpassen** oder an der Uhr unter **Einstellungen**, ab Firmware 2.6.0): Dann schaut sie nur alle 30 Minuten nach und vibriert nicht für Nachrichten. Wecker, Timer und Anrufe melden sich trotzdem.
- **Anrufe:** Klingelt das Handy, funkt die App eine Kennung aus, auf die die Uhr alle 10 Sekunden hört. Sie wacht auf, verbindet sich, vibriert und zeigt den Anruf, meist nach 5 bis 20 Sekunden. Dafür braucht die App die Freigabe **Bluetooth**.
- Hinweise aus Google Maps, Musikanzeige, Tempo und **Uhr suchen** gehen nur bei eingeschaltetem Display.
- Wach bleibt die Uhr bei laufendem Update, während ein Hintergrundbild, ein Foto oder eine Datei übertragen wird, Musik aus ihrem Lautsprecher läuft, das Mikrofon aufnimmt, offener Dateiseite, laufender Gemini-Frage und am USB-Anschluss eines PCs.

### Tiefschlaf
- **Einschlafen:** BOOT halten. Nach 1 Sekunde steht „Weiter halten“, nach 3 Sekunden „Tiefschlaf“: dann loslassen. **Aufwecken:** wieder 3 Sekunden halten; die Uhr startet dann neu.
- Im Tiefschlaf ist alles aus ausser dem Wecker: keine Anrufe, kein Timer, keine Schritte. Der bisherige Chatverlauf geht verloren, die Kontakte bleiben.
- Die Uhr verbindet sich nicht und vibriert nicht für Nachrichten (ab Firmware 2.18.0, vorher alle 30 Minuten). Das spart am meisten Akku.
- Die Handy-App hebt die neuesten Mitteilungen auf und schickt sie, sobald die Uhr wieder an und verbunden ist. Ab App 1.16.0 steht dabei die Uhrzeit, zu der sie kamen.

Stürzt die Uhr ab oder hängt sie, startet sie neu und meldet es der App. Unter **Einstellungen → Protokoll teilen** steht dann eine Zeile mit „Start:“.

Fällt der Akku unter 20 %, vibriert die Uhr einmalig viermal, nach dem Laden beim nächsten Mal wieder (nicht im Tiefschlaf).
Bei Nachrichten, Anrufen, Timer, Navigationsanweisungen, Tagesziel und Handysuche vibriert die Uhr (abschaltbar unter **Einstellungen → Vibration**). Dafür muss ein Vibrationsmotor an den Lötpunkten P1/P2 angeschlossen sein.
Einstellungen liegen in `/smartwatch.cfg` auf der SD-Karte.

**Tempo:** kommt vom GPS des Handys (Freigabe „Genauer Standort“).

## Apps
In der Handy-App auf der Seite **Apps** (ab Firmware 2.5.0). Alle Apps stecken schon in der Uhr; die Seite bestimmt, welche sie zeigt. Neue Apps kommen mit einem Update der Uhr, ab Firmware 2.17.0 und Handy-App 1.15.0 ohne neue Handy-App: Die Uhr schickt ihr die Liste mit Namen, Beschreibung und Symbol.
- **Hinzufügen und entfernen:** **Holen** und **Entfernen**, die Uhr ändert ihre Liste sofort. **Mehr** und **Optionen** bleiben immer.
- **Anordnen:** am Griff rechts ziehen.
- Schläft die Uhr, übernimmt sie alles bei der nächsten Verbindung.

| App | Das kann sie |
|---|---|
| Wecker | bis zu 8, einmal oder an Wochentagen, einstellbar an Uhr und Handy. Vibriert auch aus dem Tiefschlaf und bei ausgeschalteter Vibration. BOOT oder **Schlummern** gibt 10 Minuten mehr. Ohne Reaktion versucht er es im Abstand von 10 Minuten, insgesamt dreimal |
| Timer | bis zu 8 mit eigenem Namen, am Handy unter **Apps → Timer** angelegt. Mehrere laufen gleichzeitig, auch im Schlaf (ab Firmware 2.6.0) |
| Licht | weisses oder rotes Display mit voller Helligkeit, geht nach 5 Minuten aus |
| Rechner | Grundrechenarten mit Klammern |
| Notizen | bis zu 20 zum Abhaken, am Handy oder an der Uhr geschrieben |
| Wetter | 7 Tage mit Tiefst- und Höchstwert und Regen |
| Kalender | Termine der nächsten 7 Tage aus den sichtbaren Kalendern des Handys (Freigabe **Kalender**), stündlich neu |
| Kamera | drückt den Auslöser der offenen Kamera-App, auch nach 3 Sekunden (braucht die Bedienungshilfe) |
| Würfel | ein oder zwei Würfel und Münzwurf |
| Zeichnen | mit dem Finger malen: 12 Farben, 3 Stiftdicken, Radierer und Rückgängig. **Speichern** legt ein PNG im Ordner **zeichnungen** auf der SD-Karte ab, zu sehen unter **Dateien** und in der Handy-App. Das Blatt bleibt beim Verlassen erhalten, nach einem Neustart oder Tiefschlaf ist es leer (ab Firmware 2.10.0) |
| Browser | Webseiten lesen und suchen, ohne Handy, siehe [Browser](#browser) (ab Firmware 2.13.0) |
| Mikrofon | nimmt auf, bis du stoppst (höchstens 2 Stunden), auch mit dunklem Display; ein roter Punkt neben der Akkuanzeige zeigt es an. Anhören, löschen und aufs Handy kopieren, siehe [Mikrofon](#mikrofon) (ab Firmware 2.16.0) |
| Snake, 2048 | mit Wischen gesteuert, **Beenden** führt zurück |

Der Wecker braucht die Uhrzeit vom Handy: Nach leerem Akku muss sich die Uhr zuerst einmal verbinden.

**Eine neue App programmieren:** Kennung in `APP_IDS` (`app.h`) und eine Zeile am Ende von `APPS` (`ui.cpp`) mit Name, Farbe, Beschreibung und Symbol als SVG-Pfad (24 x 24, weisse Linie). Fehlt etwas davon, bricht das Kompilieren ab. An der Handy-App ändert sich nichts, ausser die App braucht neue Daten oder Funktionen vom Handy.

## Browser
Ab Firmware 2.13.0, unter **Mehr → Browser** oder als eigene App (in der Handy-App auf der Seite **Apps** holen). Er lädt über das WLAN der Uhr, ein Handy braucht es nicht. Ist noch kein Netz gespeichert, führt **WLAN wählen** dorthin. Zeigt Version 2.13.0 immer „Die Website antwortet nicht", hilft Firmware 2.14.0.
- **Suchen:** **Suche oder Adresse** antippen. Eine Adresse wie `wikipedia.org` öffnet die Uhr direkt, alles andere sucht sie mit DuckDuckGo oder Wikipedia (umschaltbar im Menü).
- **Lesen:** Der Artikel steht zuoberst, Menüs und Fusszeile darunter. Blaue Wörter sind Verweise. Bilder lädt die Uhr erst beim Antippen, und nur JPG und PNG. Lange Seiten kommen in Teilen, **Weiterlesen** zeigt den nächsten.
- **Leiste unten:** zurück, neu laden oder abbrechen, suchen, Menü. Nach rechts wischen geht auch zurück.
- **Grosse Schrift:** im Menü ein- und ausschalten, die Uhr merkt es sich (ab Firmware 2.14.0).
- **JavaScript** (ab Firmware 2.15.0): Die Uhr zeigt zuerst die Seite, wie sie im Netz liegt, und tauscht sie aus, sobald die Skripte durch sind. Solange steht unten **Lade...**; der Knopf mit dem Kreuz bricht ab. Knöpfe, Eingabefelder und Auswahllisten der Seite lassen sich antippen. Ohne geht es schneller: im Menü **JavaScript: an** antippen.
- **Favoriten:** im Menü hinzufügen oder entfernen, bis zu 12. Sie bleiben auf der Uhr gespeichert, der Verlauf nur bis zum Neustart.

Was er nicht kann:
- **Grosse Seiten mit JavaScript:** Speicher und Tempo der Uhr reichen für kleine und mittlere Seiten. Bei sehr grossen (soziale Netzwerke, Karten, Büroprogramme) hört die Uhr nach einer Weile auf und zeigt, was ohne Skripte da ist.
- **Videos, Zeichenflächen (Canvas), Spiele** und Seiten, die sich von selbst laufend ändern: Nach dem Laden ändert sich die Seite nur, wenn du etwas antippst.
- **Anmelden:** keine Passwörter. Cookies gelten nur, solange die Seite offen ist, und gehen nicht an die Website.
- **Aussehen:** Er zeigt Text und Verweise untereinander, nicht das Layout der Seite.
- **Schrift:** nur lateinische Buchstaben, keine Emojis.
- Von sehr langen Seiten zeigt er nur den Anfang.

Verbindungen sind verschlüsselt und die Uhr prüft das Zertifikat der Website, aber nicht, ob es abgelaufen ist. Bei Seiten ohne Verschlüsselung steht oben **Nicht verschlüsselt**; Eingaben von einer verschlüsselten Seite schickt sie nie unverschlüsselt weiter.

Skripte einer Website laufen abgeschottet: Sie kommen weder an Nachrichten, Dateien und Einstellungen der Uhr noch an Geräte in deinem WLAN. Schliesst du den Browser oder öffnest eine andere Seite, ist alles davon weg.

Klappt eine Seite nicht, sagt die Uhr, woran es liegt (ab Firmware 2.14.0):

| Meldung | Was hilft |
|---|---|
| Das WLAN hat gerade kein Internet. | Router oder Hotspot prüfen; in Gastnetzen fehlt oft die Anmeldung |
| Diese Adresse findet die Uhr nicht. | Schreibweise prüfen |
| Die Website antwortet nicht. | später nochmals versuchen, die Website ist wohl gestört |
| Das Zertifikat dieser Website stimmt nicht. | nichts: Die Uhr öffnet sie zur Sicherheit nicht |
| Zu wenig Speicher für die sichere Verbindung. | Uhr neu starten |

Darunter steht klein und grau der genaue Fehler, zum Beispiel `TLS -7200, Speicher 58/7 KB`. Er hilft beim Suchen der Ursache.

## Dateien und Musik
Ab Firmware 2.8.0 und Handy-App 1.9.0. An der Uhr unter **Dateien** (vorher in der Handy-App auf der Seite **Apps** holen) oder **Mehr → Dateien ansehen**, in der Handy-App auf der Seite **Uhr**.

| | An der Uhr | In der Handy-App |
|---|---|---|
| Bilder | JPG und PNG als Vorschau | alle Bilder, die Android kennt |
| Texte | seitenweise | die ersten 200 KB |
| Musik | MP3 und WAV aus dem Lautsprecher, alle Lieder unter **Musik → Musik von der SD-Karte** (ab Firmware 2.16.0) | alles, was Android abspielt |
| Kopieren | **Aufs Handy kopieren** | in beide Richtungen, vom Handy höchstens 50 MB |
| Löschen | mit Rückfrage, Ordner nur leer | mit Rückfrage, Ordner nur leer |

- **Lieder hören:** Die Liste zeigt die MP3- und WAV-Dateien aus allen Ordnern der Karte, höchstens 2000. Antippen spielt ab dort den ganzen Ordner. Ist kein Handy verbunden, führt auch die Taste Abspielen zu dieser Liste.
- **Bluetooth-Kopfhörer:** Der Chip der Uhr kann nur Bluetooth Low Energy, Kopfhörer und Lautsprecher brauchen aber klassisches Bluetooth. Darum geht es über das Handy: an der Uhr eine Musikdatei öffnen und **Am Handy abspielen** wählen. Das Handy holt die Datei und spielt sie dort, wo es auch sonst Musik spielt.
- **Dauer:** Ein Lied braucht einige Minuten, beim zweiten Mal startet es sofort. Bricht die Übertragung ab, geht sie später an derselben Stelle weiter.
- **Ablage:** Kopierte Dateien liegen am Handy unter **Download/SmartWatch**.
- Einstellungen und Kontakte der Uhr lassen sich hier nicht löschen.

## Mikrofon
Ab Firmware 2.16.0, unter **Mehr → Mikrofon** oder als eigene App (in der Handy-App ab 1.14.0 auf der Seite **Apps** holen). Es braucht eine SD-Karte.
- Der rote Knopf startet und stoppt. Leises macht die Uhr beim Aufnehmen bis viermal lauter.
- Die Aufnahmen liegen als WAV im Ordner **aufnahmen**, eine Stunde braucht rund 115 MB.
- Ein Anruf, die Sperre bei Verlust, ein Update und der Tiefschlaf beenden die Aufnahme und speichern sie. Musik spielt die Uhr solange nicht.

## Anpassen
In der Handy-App auf der Seite **Anpassen** (ab Firmware 2.3.0). Die Vorschau zeigt sofort, wie es aussieht. Schläft die Uhr, übernimmt sie die Änderungen bei der nächsten Verbindung.
- **Zifferblatt:** Sport, Digital, Schlicht, Termine, Groß oder Klassisch. Die letzten drei gibt es ab Firmware 2.6.0; Termine zeigt den nächsten Termin und Wecker.
- **Selbst gestalten** (ab Firmware 2.6.0): Uhrzeit, Zeiger, Datum, Schritte, Akku, Wetter, Termin, Wecker und mehr mit dem Finger verschieben, Grösse und Farbe wählen. Bis zu 6 eigene lassen sich speichern.
- **Hintergrund:** eigenes Foto mit wählbarem Ausschnitt (das Zifferblatt liegt dabei schon darüber) oder eines der mitgelieferten Bilder, dazu **Abdunkeln**, damit die Schrift lesbar bleibt. Er erscheint nur auf dem Zifferblatt und braucht eine SD-Karte in der Uhr.
- **Farben:** Zeiger (oder Uhrzeit), Ringe und Text einzeln und frei.
- **Anzeigen:** Schritte, Wetter, Akku, Nachrichtenzähler, Datum, Digitalzeit und Sekunden einzeln ein- und ausblenden.
- **Schnellantworten:** bis zu 8 eigene Texte zum Antworten.
- **Einstellungen der Uhr:** Helligkeit, Display-Zeit, Schrittziel, Vibration, 24 Stunden, mph, WLAN und Energiesparmodus.

Fast alles davon steht auch an der Uhr unter **Einstellungen**. Eigene Fotos, freie Farben und die Texte der Schnellantworten gehen nur am Handy. Die Bilder liegen auf der Uhr in `/bilder`; gelöschte räumt die Uhr bei der nächsten Verbindung weg.

## Sperre
In der Handy-App auf der Seite **Uhr** (ab Firmware 2.6.0). Zuerst eine PIN mit 4 bis 8 Ziffern festlegen, dann gibt es zwei Schalter:
- **Uhr jetzt sperren:** gesperrt, bis du es ausschaltest oder die PIN an der Uhr eingibst. Schläft die Uhr, gilt es ab der nächsten Verbindung, meist innert 5 Minuten, in der Ruhezeit innert 30, im Tiefschlaf erst nach dem Aufwecken.
- **Bei jedem Einschalten sperren:** Nach jedem Einschalten des Displays verlangt die Uhr die PIN.

Gesperrt bleiben Zifferblatt, Wecker und Licht benutzbar. Neue Nachrichten und Anrufe meldet die Uhr ohne Namen und Text; annehmen geht erst nach der PIN. Nach fünf falschen Eingaben wartet sie 30 Sekunden, danach jedes Mal doppelt so lange, höchstens 32 Minuten.
PIN vergessen: in der Handy-App eine neue festlegen. Was die Sperre nicht kann, steht unter [Sicherheit](../README.md#sicherheit).

## WhatsApp und Signal
Die App **Nachrichten** zeigt oben, wer zuletzt geschrieben hat (grün: WhatsApp, blau: Signal). **Alle Kontakte** öffnet das Telefonbuch mit allen, die WhatsApp oder Signal haben. Meldungen anderer Apps stehen unter **Mitteilungen**.
- **Schreiben** geht an jeden Kontakt, tippen oder sprechen (bis 60 Sekunden; das Handy macht Text daraus, vor dem Senden kannst du ihn prüfen).
- **Antworten** auf eine Mitteilung schickt das Handy auch gesperrt.
- **Neue Nachrichten** tippt die Handy-App in WhatsApp oder Signal ein. Dafür muss das Handy entsperrt sein. Sonst steht an der Uhr „wartet“, und die Nachricht geht nach dem Entsperren von selbst weg (höchstens 12 Stunden später). In der App lassen sich wartende Nachrichten löschen.
- Vor dem Absenden prüft die App, ob der richtige Chat offen ist. Ist sie nicht sicher, sendet sie nicht und meldet es.
- Heissen zwei Leute gleich, stehen die letzten Ziffern der Nummer dahinter.
- An Gruppen geht nur Antworten. Bilder, Emojis und Tonaufnahmen gehen nicht.
- In Signal muss unter **Einstellungen → Benachrichtigungen → Anzeigen** „Name und Nachricht“ gewählt sein.
- **Fotos** (ab Firmware 2.9.0 und Handy-App 1.10.0): Unter der Nachricht steht **Foto ansehen**. Dafür gilt:
  - Das Foto muss am Handy schon geladen sein. In Signal und WhatsApp dafür den automatischen Download von Fotos einschalten; kommt es später, erscheint die Taste nachträglich.
  - Es geht nur, was die App ihrer Mitteilung beilegt, auch bei anderen Apps. Videos und Fotos zum einmaligen Ansehen gehören nicht dazu.
  - Nach einem Neustart der Handy-App oder nach 40 neueren Fotos ist es nur noch am Handy zu sehen.
- Kontakte liegen in `/kontakte.txt` und `/telefonbuch.txt` auf der SD-Karte. Der Verlauf ist nach einem Neustart leer.

## Gemini
Auf der Seite **Gemini** die Frage sprechen oder tippen. Die Handy-App tippt sie in die Gemini-App und schickt die Antwort zurück, ohne API-Schlüssel. Rückfragen gehen, **Neu** beginnt ein neues Gespräch.
- Das Handy muss entsperrt sein, die Gemini-App installiert und angemeldet. Während der Frage ist sie kurz auf dem Bildschirm zu sehen.
- Ändert Google die Gemini-App, kann das Ablesen ausfallen. Dann in der Handy-App **Einstellungen → Protokoll teilen**.

## Schritte
Der Bewegungssensor der Uhr zählt, auch bei ausgeschaltetem Display. Oben auf dem Zifferblatt stehen die Schritte von heute, der Ring aussen zeigt das Tagesziel (**Einstellungen → Schrittziel**, ab Werk 10000).
Gezählt wird ab 10 Schritten am Stück. Alle 10 Minuten gehen die Schritte an die Handy-App. Sie zeigt sie auf der Seite **Uhr** nach Woche und Monat; ein Tipp auf einen Balken zeigt den Tag.

## Akkuverlauf
Die Uhr notiert den Akkustand laufend, auch im Schlaf, und gibt ihn bei jeder Verbindung weiter (ab Firmware 2.6.0). Die Seite **Uhr** zeigt die Kurve der letzten 2 oder 7 Tage und schätzt daraus, wie lange der Akku noch reicht.

Darunter steht ab App 1.20.0, wie viele Stunden die Uhr **von 80 % auf 20 %** hält, gemessen beim letzten Mal zwischen zwei Ladungen. Lief der Akku nicht durch den ganzen Bereich, rechnet die App aus dem gemessenen Teil hoch und schreibt „Geschätzt“ dazu. Tiefschlaf und ausgeschaltete Zeit zählen nicht mit, sobald die Uhr mehr als 3 Stunden lang nichts gemessen hat.

## Sicherung
In der Handy-App unter **Einstellungen → Sicherung**. Die Datei enthält Zifferblätter, eigene Bilder, Apps, Wecker, Timer, Notizen, Antworten, Schritte und Akkuverlauf, aber keine PIN, Nachrichten oder Kopplung. Sie ist nicht verschlüsselt. Beim Wiederherstellen ersetzt sie die Einstellungen; eine schlafende Uhr übernimmt sie bei der nächsten Verbindung.

## Navigation einrichten
Es braucht kein Google Maps, nur die SmartWatch-App ab 1.18.0. Das Handy muss dabei sein, denn die Uhr hat kein GPS. Beim ersten Mal in der App den Standort erlauben.

- **An der Uhr:** unter **Navigation** auf **Ziel suchen** oder **Meine Ziele**, dann Auto, Fahrrad oder Zu Fuss wählen. Die Taste rechts unten beendet die Navigation.
- **Am Handy:** in der App unter **Uhr → Navigation**. Dort lassen sich Ziele speichern und die Ansagen ausschalten.
- Kurz vor dem Abbiegen vibriert die Uhr, auch bei dunklem Display. Dafür bleibt sie während der Fahrt verbunden und braucht mehr Strom.
- Wer von der Route abkommt, bekommt eine neue.

**Ohne Internet:** In der App unter **Navigation** die Umgebung (10, 20 oder 40 km) speichern, am besten im WLAN. Danach gehen Suche und Route auch ohne Empfang. Gefunden werden dann Strassen, Orte, Geschäfte und Haltestellen, aber keine Hausnummern. Ohne gespeicherte Umgebung braucht es Internet am Handy.

Verkehr und Staus kennt die Navigation nicht. Die Daten stammen von OpenStreetMap und können Fehler haben; was auf der Strasse signalisiert ist, geht vor.

Läuft am Handy Google Maps, zeigt die Uhr weiterhin auch dessen Hinweise, aber ohne Linie auf der Karte.

### Karte
Die Navigationsseite zeigt eine Karte von OpenStreetMap um die eigene Position. Ab Firmware 2.21.0:
- **Antippen** öffnet sie im Vollbild. Dort mit einem Finger verschieben, mit zwei Fingern oder **+** und **−** zoomen. Der blaue Pfeil bringt sie zur eigenen Position zurück, beim Navigieren geschieht das nach 20 Sekunden von selbst. Schliessen mit **×**.
- **Fahrtrichtung oben:** Die Karte dreht sich mit und zeigt mehr von dem, was vor dir liegt. Auch die Namen darauf drehen sich, denn sie sind Teil der Bilder.
- **Zoom:** beim Navigieren von selbst näher vor dem Abbiegen und weiter weg auf langen Strecken. Wer selbst zoomt, behält seine Stufe eine Minute lang.
- **Hell, dunkel oder automatisch** (dunkel, sobald es draussen dunkel ist) und das Mitdrehen sind unter **Mehr → Einstellungen** und in der Handy-App (ab 1.19.0) unter **Anpassen** wählbar.
- **Kartenbilder** kommen von der SD-Karte, sonst über WLAN, sonst über Bluetooth vom Handy (ab App 1.19.0, langsamer). Geladene Ausschnitte bleiben auf der SD-Karte in `/karten` und gehen danach auch ohne Verbindung. Fehlen Bilder, steht der Grund auf der Karte; die Route ist trotzdem zu sehen.
- Die Position kommt vom GPS des Handys; ein grauer Punkt heisst, dass sie veraltet ist. Der Server von OpenStreetMap sieht, welcher Ausschnitt abgerufen wird.

## Neustart
Unter **Mehr → Neu starten** (ab Firmware 2.22.0). Die Uhr fragt nach, speichert Schritte und eine laufende Aufnahme und startet dann. Stoppuhr und Chatverlauf gehen verloren. Einstellungen, Wecker, laufende Timer und die Kopplung bleiben.

## Update
Die Version der Uhr steht unter **Mehr**. In der Handy-App unter **Update** (Display der Uhr dabei einschalten):
- **Neuste Version:** kommt aus den GitHub-Releases dieses Repositorys, ältere stehen unter **Alle Versionen der Uhr**.
- **Branch:** `main` steht für die fertigen Versionen. Jeder andere Branch bietet seinen neusten Stand als Testversion an.
- **Eigene Version für die Uhr:** in der Arduino IDE **Sketch → Kompilierte Binärdatei exportieren**, die Datei `SmartWatch.ino.bin` (nicht `merged` oder `bootloader`) aufs Handy kopieren und wählen.

An der Uhr mit **Installieren** bestätigen. Bricht die Übertragung ab, bleibt die alte Version. Ohne Handy geht es auch mit `tools/update.html` in Chrome am PC: an der Uhr **Mehr → Update vom Handy** öffnen und am Handy Bluetooth ausschalten. Beim ersten Mal den PC vorher über **Mehr → Handy koppeln** koppeln.

Die Handy-App aktualisiert sich auf derselben Seite unter **Handy-App**. Beim ersten Mal fragt Android, ob die App Apps installieren darf.

Nach jedem Push auf einen anderen Branch als `main` baut GitHub dessen Firmware und ersetzt die Vorabversion mit dem Tag `branch/<Name>`. Einige Minuten später steht sie in der App. Wird der Branch gelöscht, verschwindet auch sie.

Ein Release der Uhr entsteht von selbst: `FW_VERSION` in `app.h` erhöhen und auf `main` übernehmen. Die Handy-App hat eigene Releases mit dem Tag `app-<versionName>` und einer Datei `SmartWatch-App-<versionName>.apk`. `versionName` und `versionCode` stehen in `SmartWatch-App/app/build.gradle.kts`, beide erhöhen. Auch das geht auf `main` von selbst, wenn im Repository unter **Settings → Secrets and variables → Actions** die Secrets `SMARTWATCH_KEYSTORE_BASE64` (die Schlüsseldatei als Base64) und `SMARTWATCH_KEYSTORE_PASSWORD` stehen.

## Handy-App bauen
`SmartWatch-App/` in Android Studio öffnen oder dort `./gradlew assembleRelease` ausführen. Der Schlüssel kommt über `SMARTWATCH_KEYSTORE` (Pfad) und `SMARTWATCH_KEYSTORE_PASSWORD`. Nur mit demselben Schlüssel lässt sich eine neue APK über die alte installieren.

## Stromsparen
Ist das Display aus, schläft die ganze Uhr, siehe „Schlaf bei dunklem Display“. Ab Firmware 2.11.0 spart sie auch sonst:
- **WLAN** geht nur an, solange es gebraucht wird: Karte, Browser, Dateien über WLAN, Netz wählen, oder wenn die Uhrzeit fehlt. Karte und Browser brauchen darum beim Öffnen ein paar Sekunden zum Verbinden.
- **Prozessor:** voller Takt beim Berühren, bei Bewegung und beim Übertragen, sonst ein Drittel davon.
- **Mikrofon und Lautsprecher** sind schon ab dem Start in Ruhe.
- **Handy nicht in Reichweite:** Die Uhr sucht es weiterhin alle 5 Minuten, aber zwei von drei Malen nur 10 statt 25 Sekunden lang.

## Bewegungen
Ab Firmware 2.12.0 gleiten die Seiten: Apps wachsen aus ihrem Symbol, Zurück schiebt nach rechts weg, das Zifferblatt kommt von oben über die Seite. Das Display wird weich hell und dunkel, die Ringe füllen sich beim Einschalten. Alles ist in weniger als einer Sekunde fertig; nur bei Anruf und Wecker läuft eine Welle, bis zu einer Minute. Im Energiesparmodus wechselt alles ohne Bewegung.

Eine Seite wird dafür einmal in ein Bild gezeichnet und dann nur noch verschoben (`motion.cpp`). Neue Bewegungen brauchen immer ein Ende, sonst läuft der Prozessor dauernd mit vollem Takt.

Die Handy-App (ab 1.12.0, `Motion.kt`) richtet sich nach „Animationen entfernen“ in den Android-Einstellungen.

## Grenzen
- Google Maps: nur Abbiegehinweise vom Handy, keine Karte.
- Dateien: Webseite mit Passwort, aber ohne Verschlüsselung. Nur in vertrauten Netzen oder über den Hotspot nutzen.
- Was geschützt ist und was nicht, steht im Abschnitt [Sicherheit](../README.md#sicherheit).

## Prüfen über USB
Schläft die Uhr, fehlt der USB-Anschluss am PC: BOOT drücken. Im seriellen Monitor: `a` prüft das Mikrofon 2 Sekunden lang, `v` vibriert, `b` wirkt wie die BOOT-Taste.
