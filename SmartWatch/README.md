# SmartWatch (Waveshare ESP32-S3-Touch-AMOLED-2.06)

Arduino IDE: **ESP32S3 Dev Module**, PSRAM **OPI PSRAM**, Flash Size **16MB**, Partition Scheme **16M Flash (3MB APP/9.9MB FATFS)**, USB CDC On Boot **Enabled**.

## Handy verbinden (Android)
1. App **Gadgetbridge** installieren (F-Droid oder gadgetbridge.org).
2. Gerät hinzufügen: die Uhr heisst **Bangle.js xxxx**. Nicht über die Android-Bluetooth-Einstellungen koppeln.
3. Gadgetbridge den Zugriff auf Benachrichtigungen, Anrufe und Kontakte erlauben.
4. In den Geräteeinstellungen "Text as Bitmaps" ausgeschaltet lassen.
5. Wetter braucht eine Wetter-App, die Gadgetbridge beliefert (z. B. Breezy Weather).

## Bedienung
Wischen nach links/rechts: Uhr, Nachrichten, Navigation, Tempo, Musik, Stoppuhr/Timer, Mehr, Einstellungen.
Das Display geht nach der eingestellten Zeit aus; Antippen weckt es.
Einstellungen liegen in `/smartwatch.cfg` auf der SD-Karte.

**Tempo:** kommt vom GPS des Handys. In Gadgetbridge in den Geräteeinstellungen das Teilen der Handy-GPS-Daten einschalten und den Standortzugriff erlauben.

## WhatsApp und Signal
Auf der Seite **Nachrichten** gibt es für beide Apps eine eigene Chat-Ansicht (Einzelchats und Gruppen).
- Es erscheinen nur Nachrichten, die ankommen, während die Uhr verbunden ist. Der Verlauf ist nach einem Neustart leer.
- Pro eingegangener Nachricht ist eine Antwort möglich (Vorgabe von Gadgetbridge).
- Neue Chats beginnen, Bilder, Emojis und Sprachnachrichten gehen nicht.
- In Signal muss unter **Einstellungen → Benachrichtigungen → Anzeigen** „Name und Nachricht“ gewählt sein.

## Schritte
Der Bewegungssensor der Uhr zählt, auch bei ausgeschaltetem Display. Oben auf dem Zifferblatt stehen die Schritte von heute, der blaue Ring zeigt das Tagesziel (`STEP_GOAL` in `app.h`, 10000).
Gezählt wird ab 10 Schritten am Stück. Alle 10 Minuten gehen die neuen Schritte an Gadgetbridge.

## Navigation einrichten
1. Gadgetbridge: Einstellungen → Benachrichtigungen: **Google Maps muss erlaubt** sein (App-Liste).
2. Gadgetbridge: in den Navigations-Einstellungen die Weiterleitung für Google Maps eingeschaltet lassen.
3. In Google Maps die Route mit **Starten** beginnen; die Vorschau reicht nicht.

Unten auf der Navigationsseite steht, welche Daten die Uhr zuletzt vom Handy erhalten hat.

### Karte
Die Navigationsseite zeigt eine Karte von OpenStreetMap um die eigene Position (Norden oben, Zoom mit + und -).
- Position: in Gadgetbridge bei der Uhr die GPS-Übertragung vom Handy einschalten.
- Kartenbilder: über WLAN (unterwegs Handy-Hotspot, 2,4 GHz). Bereits geladene Ausschnitte liegen auf der SD-Karte in `/karten` und gehen auch ohne WLAN.
- Beim Laden sieht der Server von OpenStreetMap, welcher Kartenausschnitt abgerufen wird.
- Die Routenlinie von Google Maps ist nicht verfügbar, nur Pfeil, Distanz und Anweisung.

## Update über Bluetooth
1. Arduino IDE: **Sketch → Kompilierte Binärdatei exportieren** (Partition: **16M Flash (3MB APP/9.9MB FATFS)**, Flash Size **16MB**).
2. An der Uhr: **Mehr → Update über Bluetooth**. In Gadgetbridge die Uhr trennen.
3. Am PC `tools/update.html` in Chrome oder Edge öffnen, die Datei `SmartWatch.ino.bin` wählen (nicht `merged`/`bootloader`).

## Stromsparen
Ist das Display aus, gehen Panel und WLAN schlafen und der Prozessor läuft langsamer; Bluetooth bleibt verbunden.

## Grenzen
- Google Maps: nur Abbiegehinweise vom Handy, keine Karte.
- Antworten geht nur bei Nachrichten, die auch am Handy eine Antwortfunktion haben.
- Dateien: einfache Webseite ohne Verschlüsselung, nur in vertrauten Netzen oder über den Hotspot nutzen.
- Bluetooth ist ohne Kopplung: Ist kein Handy verbunden, kann sich ein fremdes Gerät in der Nähe verbinden.
