package io.github.blackberry5155.smartwatch

import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.time.LocalDate
import java.time.LocalDateTime

class HistoryTest {
    private val t0 = System.currentTimeMillis() / 60_000 - 3000

    @Test fun `Akkuverlauf merkt sich jeden Punkt einmal`() {
        val file = File.createTempFile("akku", ".txt")
        val log = BatteryLog(file)
        assertNull(log.add("")); assertNull(log.add("x:1:0,5:50:0,${t0}:101:0"))
        assertEquals(t0 + 30, log.add("${t0 + 30}:79:0,$t0:80:1"))
        assertEquals(t0 + 30, log.add("$t0:80:1,${t0 + 30}:79:0"))
        assertEquals(listOf(Charge(t0, 80, true), Charge(t0 + 30, 79, false)), log.all)
        assertEquals(log.all, BatteryLog(file).all)
        log.add("${t0 - 70L * 1440}:50:0"); assertEquals("zu alt", 2, log.all.size)
        file.delete()
    }
    @Test fun `Verbrauch zaehlt seit dem letzten Laden`() {
        fun c(h: Int, p: Int, on: Boolean = false) = Charge(t0 + h * 60, p, on)
        assertNull(BatteryLog.drain(listOf(c(0, 90), c(2, 80))))
        assertNull(BatteryLog.drain(listOf(c(0, 90), c(9, 88))))
        assertEquals(2.0, BatteryLog.drain(listOf(c(0, 20), c(1, 60, true), c(2, 100, true), c(3, 100), c(8, 91), c(13, 80)))!!, 0.001)
        assertEquals("geladen, während die Uhr aus war", 1.0, BatteryLog.drain(listOf(c(0, 30), c(5, 100), c(15, 90)))!!, 0.001)
        assertNull(BatteryLog.drain(listOf(c(0, 90), c(10, 50), c(11, 55, true)))); assertNull(BatteryLog.drain(emptyList()))
        assertEquals(listOf("weniger als 1 Std.", "5 Std.", "2 Tage", "2 Tage 3 Std."), listOf(0.2, 5.4, 48.0, 51.0).map(BatteryLog::duration))
    }
    @Test fun `Schritte nach Woche und Monat`() {
        val today = LocalDate.of(2026, 12, 30)                             // Mittwoch
        val all = StepHistory.parse("20261228:5000,20261230:100,20261221:7000,20261131:5,x:3,20261101:9,20260101:-4")
        assertEquals(setOf("20261228", "20261230", "20261221", "20261101"), all.keys)
        val week = StepHistory.span(all, false, 0, today)
        assertEquals(LocalDate.of(2026, 12, 28), week.first().date); assertEquals(listOf(5000, null, 100, null, null, null, null), week.map { it.count })
        assertEquals(7000, StepHistory.span(all, false, 1, today).first().count)
        StepHistory.span(all, true, 1, today).let { assertEquals(30, it.size); assertEquals(9, it.first().count) }
        assertEquals(28, StepHistory.span(all, true, 1, LocalDate.of(2027, 3, 31)).size)
        assertEquals(LocalDate.of(2026, 11, 1), StepHistory.oldest(all))
        assertEquals(mapOf("20261228" to 6000, "20261229" to 1), StepHistory.merge(mapOf("20261228" to 6000), mapOf("20261228" to 20, "20261229" to 1)))
    }
    @Test fun `Zifferblaetter wie in der Firmware`() {
        val code = File("../../SmartWatch/face.cpp").readText()
        val built = Regex("LAYOUTS\\[] = \\{(.*?)\\};", RegexOption.DOT_MATCHES_ALL).find(code)!!.groupValues[1].let { Regex("\"([^\"]+)\"").findAll(it).map { m -> m.groupValues[1] }.toList() }
        assertEquals(built, FaceLayout.BUILT_IN.map { it.text() })
        assertEquals(Regex("KINDS\\[] = \"(\\w+)\"").find(code)!!.groupValues[1].toSet(), FaceLayout.KINDS.keys)
        assertEquals(Look.CUSTOM - Look.AGENDA, FaceLayout.BUILT_IN.size)
        val all = FaceLayout(FaceLayout.name("Ä|ß 🙂\nx".repeat(9)), List(FaceLayout.MAX_ITEMS) { FaceLayout.Item('T', 405, 499, 3, "FFFFFF") })
        assertTrue("${all.text()}", all.text().toByteArray().size <= 600); assertEquals(all, FaceLayout.parse(all.text()))
        assertTrue(Protocol.line("config", "faces" to Look(faces = List(Look.MAX_FACES) { all }).fields()["faces"]).length <= Protocol.MAX_LINE)
        assertNull(FaceLayout.parse("nichts")); assertNull(FaceLayout.parse("a|X,1,1,1,t")); assertEquals(1, FaceLayout.parse("a|T,1,1,1,t;T,900,1,1,t;T,1,1,4,t;T,1,1,1,rot")!!.items.size)
        for (k in FaceLayout.KINDS.keys) assertEquals(k, FaceLayout.fresh(k).kind)
    }
    @Test fun `Eigene Zifferblaetter speichern und loeschen`() {
        val a = FaceLayout.START; val b = FaceLayout.BUILT_IN[1]
        var look = Look().keep(null, a); assertEquals(Look.CUSTOM, look.face); assertEquals(a, look.layout)
        look = look.keep(null, b); assertEquals(1, look.custom); assertEquals("Groß", look.faceName())
        look = look.keep(0, b); assertEquals(listOf(b, b), look.faces); assertEquals(0, look.custom)
        look = look.copy(custom = 1).drop(0); assertEquals(0, look.custom); assertEquals(Look.CUSTOM, look.face)
        look = look.drop(0); assertEquals(Look.DIGITAL, look.face); assertNull(look.layout)
        repeat(9) { look = look.keep(null, a) }; assertEquals(Look.MAX_FACES, look.faces.size)
    }
    @Test fun `Naechster Wecker`() {
        val now = LocalDateTime.of(2026, 12, 28, 8, 0)                     // Montag
        assertNull(WatchFace.nextAlarm(listOf(WakeTime(600, 0, false)), now))
        assertEquals("10:00", WatchFace.nextAlarm(listOf(WakeTime(600)), now)); assertEquals("Di 07:00", WatchFace.nextAlarm(listOf(WakeTime(420), WakeTime(430)), now))
        assertEquals("Mo 07:00", WatchFace.nextAlarm(listOf(WakeTime(420, 1)), now)); assertEquals("Sa 09:00", WatchFace.nextAlarm(listOf(WakeTime(540, 96)), now))
    }
}
