# SmartWatch (Waveshare ESP32-S3-Touch-AMOLED-2.06)

Arduino IDE: **ESP32S3 Dev Module**, PSRAM **OPI PSRAM**, Partition Scheme **Huge APP**, USB CDC On Boot **Enabled**.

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

## Navigation einrichten
1. Gadgetbridge: Einstellungen → Benachrichtigungen: **Google Maps muss erlaubt** sein (App-Liste).
2. Gadgetbridge: in den Navigations-Einstellungen die Weiterleitung für Google Maps eingeschaltet lassen.
3. In Google Maps die Route mit **Starten** beginnen; die Vorschau reicht nicht.

Unten auf der Navigationsseite steht, welche Daten die Uhr zuletzt vom Handy erhalten hat.

## Grenzen
- Google Maps: nur Abbiegehinweise vom Handy, keine Karte.
- Antworten geht nur bei Nachrichten, die auch am Handy eine Antwortfunktion haben.
- Dateien: einfache Webseite ohne Verschlüsselung, nur in vertrauten Netzen oder über den Hotspot nutzen.
- Bluetooth ist ohne Kopplung: Ist kein Handy verbunden, kann sich ein fremdes Gerät in der Nähe verbinden.
