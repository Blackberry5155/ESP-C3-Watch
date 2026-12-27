package io.github.blackberry5155.smartwatch

import org.junit.Assert.*
import org.junit.Test

class ProtocolTest {
    private fun file(name: String) = javaClass.getResourceAsStream("/$name")!!.readBytes()

    @Test fun `Zeilen sind ASCII und richtig maskiert`() {
        assertEquals("GB({\"t\":\"notify\",\"id\":7,\"title\":\"Zo\\u00e9 \\\"x\\\\\",\"body\":\"a\\nb\",\"reply\":true})\n",
            Protocol.line("notify", "id" to 7L, "title" to "Zoé \"x\\", "body" to "a\nb", "reply" to true, "weg" to null))
    }
    @Test fun `Kürzen rechnet die kodierte Länge`() {
        val s = Protocol.fit("ä".repeat(2000), 3000)
        assertEquals("ä".repeat(500) + "...", s)
        assertEquals("kurz", Protocol.fit("kurz", 4))
        assertTrue(Protocol.line("ai", "id" to 1073741823L, "s" to "note", "q" to Protocol.fit("ü".repeat(999), 900), "a" to Protocol.fit("ü".repeat(9999), Protocol.MAX_LINE - 1000)).length < 6000)
    }
    @Test fun `Namen wie auf der Uhr`() {
        assertEquals("Anna Müller", Protocol.watchName("Anna 🌸 Müller 🎉"))
        assertEquals("", Protocol.watchName("🎉"))
        assertEquals("Familie", Messages.chatName("Familie (3 Nachrichten)"))
        assertEquals("Anna (2)", Messages.chatName("Anna (2)"))
    }
    @Test fun `Versionen vergleichen`() {
        assertTrue(Protocol.isNewer("v2.10.0", "2.9.1")); assertFalse(Protocol.isNewer("2.0.0", "2.0")); assertFalse(Protocol.isNewer("1.9", "2.0.0"))
    }
    @Test fun `Ton der Uhr wird richtig entpackt`() {
        val want = file("pcm.bin"); val got = Adpcm.decode(file("adpcm.bin"))
        assertEquals(want.size, got.size)
        fun at(b: ByteArray, i: Int) = ((b[2 * i + 1].toInt() shl 8) or (b[2 * i].toInt() and 255)).toDouble()
        var signal = 0.0; var noise = 0.0
        for (i in 0 until want.size / 2) { signal += at(want, i) * at(want, i); val d = at(want, i) - at(got, i); noise += d * d }
        val db = 10 * Math.log10(signal / noise)
        assertTrue("Störabstand $db dB", db > 10)
    }

    /** Wie sendVoice() in ai.cpp: Fenster von 8 Paketen, bei Stillstand ab der Bestätigung neu. */
    @Test fun `Tonübertragung übersteht verlorene Pakete und Bestätigungen`() {
        val r = java.util.Random(3)
        repeat(200) { round ->
            val data = ByteArray(1 + r.nextInt(20000)).also(r::nextBytes); val chunk = 16 + r.nextInt(225)
            val buffer = VoiceBuffer(1, data.size)
            var base = 0; var next = 0; var steps = 0
            while (base < data.size) {
                assertTrue("Runde $round hängt", ++steps < 20000)
                if (next < data.size && next - base < 8 * chunk) {
                    val n = minOf(chunk, data.size - next)
                    val packet = byteArrayOf(next.toByte(), (next shr 8).toByte(), (next shr 16).toByte(), 0) + data.copyOfRange(next, next + n)
                    next += n
                    if (r.nextInt(100) < 5) continue
                    val ack = buffer.add(packet) ?: continue
                    if (r.nextInt(100) >= 5 && ack > base) { base = ack; next = maxOf(next, base) }
                } else next = base
            }
            assertTrue(buffer.complete)
            assertArrayEquals(Adpcm.decode(data), buffer.pcm())
        }
    }

    @Test fun `Antwort der Gemini-App herauslesen`() {
        fun t(s: String, d: String = "", button: Boolean = false, edit: Boolean = false) = Item(s, d, "", button, edit)
        val q = "Wie hoch ist der Säntis?"
        val screen = listOf(t("Gemini"), t("Alte Frage"), t("Alte Antwort"), t(q), t("Denkprozess anzeigen"), t("Der Säntis ist 2502 Meter hoch."), t("2502 Meter"),
            t("Er liegt in der Ostschweiz."), t("", "Gute Antwort", true), t("Kopieren", "", true), t("Gemini ist eine KI und kann Fehler machen."), t("Frag Gemini", edit = true), t("2.5 Flash"))
        assertEquals(listOf("Der Säntis ist 2502 Meter hoch.", "Er liegt in der Ostschweiz."), ScreenText.answer(screen, q, emptySet()))
        // Frage aus dem Bild gescrollt: nur Neues zählt
        val without = screen.filter { it.text != q }
        assertEquals(listOf("Der Säntis ist 2502 Meter hoch.", "Er liegt in der Ostschweiz."), ScreenText.answer(without, q, setOf("Gemini", "Alte Frage", "Alte Antwort")))
        assertEquals(emptyList<String>(), ScreenText.answer(screen.take(5) + t("Frag Gemini", edit = true), q, emptySet()))
        assertEquals(listOf("a", "b", "c"), ScreenText.merge(listOf("a", "b"), listOf("b", "c")))
        assertTrue(ScreenText.isBusy(listOf(t("", "Antwort stoppen", true)))); assertTrue(ScreenText.isBusy(listOf(t("", "Stop response", true))))
        assertFalse(ScreenText.isBusy(screen))
    }
    @Test fun `Senden-Knopf`() {
        fun i(d: String, id: String = "", edit: Boolean = false) = Item("", d, id, true, edit)
        for (d in listOf("Senden", "Send", "Nachricht senden", "Send message", "Prompt senden", "Submit")) assertTrue(d, ScreenText.isSend(i(d)))
        for (d in listOf("Bild senden an", "Sendezeit", "Sprachnachricht", "Mikrofon")) assertFalse(d, ScreenText.isSend(i(d)))
        assertTrue(ScreenText.isSend(i("", "com.whatsapp:id/send"))); assertFalse(ScreenText.isSend(i("", "com.whatsapp:id/send_media")))
    }

    @Test fun `Gleiche Namen bleiben unterscheidbar`() {
        val w = ChatApp.WHATSAPP; val s = ChatApp.SIGNAL
        val all = Contacts.unique(listOf(
            Contacts.Row(w, "Anna", 1, "41791112233@s.whatsapp.net", 10), Contacts.Row(w, "Anna", 2, "41794445566@s.whatsapp.net", 11),
            Contacts.Row(s, "Anna", 1, "+41791112233", 12), Contacts.Row(w, "Beat", 3, "41790000001@s.whatsapp.net", 13),
            Contacts.Row(w, "Beat", 3, "41790000002@s.whatsapp.net", 14), Contacts.Row(w, "", 4, "1@s.whatsapp.net", 15), Contacts.Row(w, "Cem", 5, "99887766@lid", 16)))
        assertEquals(listOf("Anna ...2233", "Anna ...5566", "Anna", "Beat", "Cem"), all.map { it.name })
        assertEquals("Anna", all[0].title); assertEquals("41791112233", all[0].phone); assertEquals("", all[4].phone)
    }

    @Test fun `Navigation zerlegen`() {
        assertEquals(Navigation.Step("200 m", "Links abbiegen auf Bahnhofstrasse", "14:32", "left"), Navigation.parse("200 m · Links abbiegen auf Bahnhofstrasse", "", "12 Min. · 5 km · Ankunft 14:32"))
        assertEquals(Navigation.Step("1,2 km", "Seestrasse", "9:05", "continue"), Navigation.parse("1,2 km", "Seestrasse", "9:05 Ankunft"))
        assertEquals(Navigation.Step("", "Halb rechts halten", "", "right_slight"), Navigation.parse("Halb rechts halten", "", ""))
    }
    @Test fun `Firmware-Dateien prüfen`() {
        val good = ByteArray(200_000).also { it[0] = 0xE9.toByte(); it[12] = 9; it[32] = 0x32; it[33] = 0x54; it[34] = 0xCD.toByte(); it[35] = 0xAB.toByte() }
        assertNull(Firmware.problem(good))
        assertNotNull(Firmware.problem(good.clone().also { it[12] = 5 })); assertNotNull(Firmware.problem(good.clone().also { it[32] = 0 }))
        assertNotNull(Firmware.problem(ByteArray(20))); assertNotNull(Firmware.problem(good.copyOf(4_000_000)))
        System.getenv("FIRMWARE")?.let { assertNull(Firmware.problem(java.io.File(it).readBytes())) }
    }
}
