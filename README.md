# ESP-C3-Watch

Eigene Smartwatch-Software für die **Waveshare ESP32-S3-Touch-AMOLED-2.06**, dazu eine Android-App. Die Uhr zeigt Nachrichten und Anrufe, du kannst darauf antworten, Gemini fragen, navigieren und Schritte zählen.

![Zifferblatt, Apps, Chat und Gemini auf der Uhr](docs/uhr.png)

*Bilder aus der Simulation.*

## Was sie kann
- **WhatsApp und Signal:** lesen, antworten und neue Nachrichten schreiben, getippt oder gesprochen
- **Fotos:** was dir jemand schickt, an der Uhr mit **Foto ansehen** öffnen und durch Antippen vergrössern. Das geht auch mit Bildern auf der SD-Karte
- **Anrufe:** Vibration und Anzeige, auch wenn die Uhr schläft
- **Gemini:** Frage sprechen oder tippen, die Antwort steht auf der Uhr. Läuft über die Gemini-App am Handy, ohne API-Schlüssel
- **Navigation:** Ziel an der Uhr oder am Handy suchen, Auto, Fahrrad oder zu Fuss. Die Uhr zeigt Pfeil, Ankunft und die Route auf der Karte, auf Wunsch sagt das Handy die Abbiegungen an. Die Karte gibt es hell und dunkel, sie dreht sich mit und lässt sich im Vollbild verschieben und zoomen. Ohne Google Maps, auch ohne Internet
- **Alltag:** Schritte, Tempo, Musik, Wecker, Taschenlampe, Stoppuhr, mehrere Timer mit Namen und Handysuche
- **Dateien:** Bilder, Texte und Musik auf der SD-Karte ansehen und abspielen, an der Uhr und in der App. Kopieren in beide Richtungen und Löschen
- **Mikrofon:** Aufnahmen auf die SD-Karte, an der Uhr anhören oder aufs Handy kopieren
- **Musik von der SD-Karte:** alle Lieder in einer Liste, aus dem Lautsprecher der Uhr oder über das Handy in dessen Bluetooth-Kopfhörer
- **App-Store:** in der Handy-App wählen, welche Apps die Uhr zeigt und in welcher Reihenfolge. Dazu gibt es Rechner, Notizen, Wetter, Kalender, Kamera-Auslöser, Würfel, Snake und 2048
- **Browser:** suchen und Webseiten lesen, auch mit JavaScript, direkt über das WLAN der Uhr und ohne Handy
- **Zeichnen:** mit dem Finger auf der Uhr malen und als Bild auf der SD-Karte speichern
- **Anpassen:** sechs Zifferblätter oder ein selbst gestaltetes, eigenes Hintergrundbild, Farben, Anzeigen und Schnellantworten
- **Sperre:** PIN für die Uhr, auch vom Handy aus
- **Verlauf:** Schritte nach Woche und Monat und die Akkukurve der Uhr, dazu wie viele Stunden sie von 80 % auf 20 % hält
- **Sicherung:** alle Einstellungen in eine Datei sichern und wiederherstellen
- **Updates:** Uhr und App holen neue Versionen von GitHub, die Uhr nimmt auch eine eigene `.bin`-Datei
- **Schlaf:** Bei dunklem Display schläft die Uhr und schaut alle 5 Minuten nach Nachrichten, in der Ruhezeit alle 30 Minuten und ohne Vibration

## Was du brauchst
- Waveshare ESP32-S3-Touch-AMOLED-2.06
- Android-Handy ab Version 13
- microSD-Karte für Kontakte, Einstellungen, Hintergrundbilder und Karten
- Vibrationsmotor an den Lötpunkten P1/P2, wenn die Uhr vibrieren soll

## Einrichten
### 1. Uhr
Beim ersten Mal per USB-Kabel mit der Arduino IDE:
1. Im Boardverwalter **esp32 von Espressif 3.3.13** installieren.
2. Im Bibliotheksverwalter **lvgl 8.4.0**, **ESP32_Display_Panel 2.0.0**, **ESP32_IO_Expander 2.0.0** und **esp-lib-utils 0.2.3** installieren.
3. `SmartWatch/SmartWatch.ino` öffnen und unter **Werkzeuge** einstellen:

   | Einstellung | Wert |
   |---|---|
   | Board | ESP32S3 Dev Module |
   | PSRAM | OPI PSRAM |
   | Flash Size | 16MB |
   | Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
   | USB CDC On Boot | Enabled |

4. **Hochladen.** Meldet Arduino „Sketch zu gross“, stimmt das Partition Scheme nicht.

Danach gehen Updates kabellos über die App.

### 2. App
1. Unter [Releases](https://github.com/Blackberry5155/ESP-C3-Watch/releases) die neuste `SmartWatch-App-….apk` am Handy laden und installieren.
2. In der App unter **Einstellungen** der Reihe nach alles erlauben. Ist etwas gesperrt: App-Info → drei Punkte → **Eingeschränkte Einstellungen zulassen**.

### 3. Koppeln
1. An der Uhr **Mehr → Handy koppeln** öffnen.
2. In der App **Uhr suchen** antippen und **Bangle.js xxxx** wählen.
3. Die 6 Ziffern, die die Uhr zeigt, innert 30 Sekunden am Handy eingeben.

![Die App: Schritte und Akkuverlauf, Anpassen und ein eigenes Zifferblatt](docs/app.png)

## Bedienen
| Aktion | So geht es |
|---|---|
| Display ein und aus | BOOT-Taste kurz drücken |
| Tiefschlaf ein und aus | BOOT-Taste 3 Sekunden halten |
| Apps öffnen | auf dem Zifferblatt zur Seite wischen |
| Apps wählen und ordnen | in der Handy-App auf der Seite **Apps** |
| Dateien ansehen | an der Uhr **Dateien** oder **Mehr → Dateien ansehen**, in der App auf der Seite **Uhr** |
| Zurück | nach rechts wischen |
| Zum Zifferblatt | nach unten wischen |

Alles Weitere steht in der [ausführlichen Anleitung](SmartWatch/README.md).

## Aktualisieren
In der App auf der Seite **Update**, an der Uhr dann **Installieren** antippen. Bricht die Übertragung ab, bleibt die alte Version. Unter **Branch** lässt sich statt `main` die Testversion eines anderen Branches wählen.

**Von Firmware 2.1.0 oder älter auf 2.2.0:** zuerst die App auf 1.3.0 bringen, dann die Uhr aktualisieren, dann einmal koppeln. Ältere Apps können sich mit der neuen Firmware nicht verbinden.

## Sicherheit
Geschützt ist:
- **Bluetooth:** verschlüsselt, nur für gekoppelte Geräte. Koppeln braucht den Code vom Display. Ist schon ein Gerät gekoppelt, geht es nur, solange **Handy koppeln** offen ist.
- **Echte Uhr:** Die App prüft bei jeder Verbindung ein Geheimnis, das sie beim Koppeln bekommen hat. Stimmt es nicht, sendet sie nichts.
- **Updates:** Die App lädt nur aus den Releases dieses Repositorys und nur mit passender Prüfsumme. Die Uhr installiert erst nach dem Antippen von **Installieren**.
- **Dateiseite:** Passwort und Schutz gegen fremde Webseiten, bei jedem Öffnen neu.
- **Sperre:** Mit einer PIN zeigt die gesperrte Uhr weder Namen noch Texte von Nachrichten, auch keine Dateien. Nach fünf falschen Eingaben wartet sie immer länger, auch nach einem Neustart.

Das solltest du wissen:
- **Fotos aus Nachrichten:** Die App hält verkleinerte Fassungen der letzten 40 nur im Arbeitsspeicher. Zur Uhr geht ein Foto erst, wenn du es dort öffnest; gespeichert wird es nicht.
- **Uhr verloren oder gestohlen:** Ohne PIN sieht jeder, der sie hat, Nachrichten und auch Codes aus Mitteilungen, solange dein Handy in der Nähe ist. Sperre sie in der App unter **Uhr → Sperre**; das wirkt nur, wenn die Uhr noch in Reichweite ist und sich meldet. Tippe sonst auf **Uhr entfernen**.
- **Grenzen der PIN:** Sie hält Neugierige ab, nicht jemanden mit Werkzeug: Über USB lässt sich der Speicher auslesen und eine andere Firmware aufspielen, und die SD-Karte ist lesbar. Das Zifferblatt bleibt sichtbar, auch ein Termin darauf.
- **Sicherungsdatei:** Sie ist nicht verschlüsselt. Notizen, Antworten und eigene Bilder stehen lesbar darin, PIN und Kopplung nicht.
- **Speicher:** Das WLAN-Passwort liegt unverschlüsselt in der Uhr, Kontakte und Notizen unverschlüsselt auf der SD-Karte.
- **Dateiseite:** Sie nutzt HTTP. Wer im selben Netz ist, kann Dateien mitlesen. Nimm den Hotspot der Uhr oder ein Netz, dem du vertraust.
- **Dateien in der App:** Dein gekoppeltes Handy sieht die SD-Karte auch bei gesperrter Uhr. Angesehenes bleibt im Zwischenspeicher der App, höchstens 500 MB.
- **Firmware:** Die Uhr prüft keine Signatur. Installiere eigene `.bin`-Dateien nur, wenn du weisst, woher sie kommen.
- **Koppeln:** Fragt Android dabei nicht nach dem Code, brich ab. Dann ist es vielleicht nicht deine Uhr.
- **Andere Dienste:** Das Wetter kommt von open-meteo.com (Standort auf etwa einen Kilometer gerundet), die Karte von OpenStreetMap. Beide sehen, welche Gegend abgefragt wird. Bei der Navigation sieht photon.komoot.io den Suchtext und deinen ungefähren Standort, routing.openstreetmap.de Start und Ziel und overpass-api.de die Gegend, die du für unterwegs speicherst. Mit **Nur ohne Internet** bleiben Suche und Route am Handy. Die Kartenbilder laden Uhr oder Handy trotzdem; das Handy behält davon bis zu 60 MB, höchstens 30 Tage lang. Termine gehen nur per Bluetooth an die Uhr.
- **Stören:** Ein Gerät in der Nähe kann die Verbindung stören oder die Uhr aufwecken, aber keine Daten lesen.

Eine Lücke gefunden? Bitte nicht als öffentliches Issue melden, sondern unter **Security → Report a vulnerability**, falls angeboten.

## Selbst bauen
```sh
# Firmware
arduino-cli compile -b esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,CDCOnBoot=cdc --output-dir out SmartWatch

# App: prüfen und bauen
cd SmartWatch-App
./gradlew testDebugUnitTest assembleDebug
```
Wie Releases entstehen und signiert werden, steht in der [Anleitung](SmartWatch/README.md#update).

## Aufbau
| Ordner | Inhalt |
|---|---|
| `SmartWatch/` | Firmware der Uhr |
| `SmartWatch-App/` | Android-App (Kotlin, Compose) |
| `ESP-Watch/` | erstes Programm, wird nicht mehr weiterentwickelt |
| `backup_SmartWatch_v1` bis `v5` | alte Stände, ohne die Sicherheitskorrekturen |

## Lizenz
[MIT](LICENSE)
