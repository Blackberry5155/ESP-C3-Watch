package io.github.blackberry5155.smartwatch

import io.github.blackberry5155.smartwatch.SpeechPack.Event
import io.github.blackberry5155.smartwatch.SpeechPack.Languages
import kotlinx.coroutines.*
import org.junit.Assert.*
import org.junit.Test

@org.junit.runner.RunWith(org.robolectric.RobolectricTestRunner::class)
@org.robolectric.annotation.Config(sdk = [35])
class SpeechPackTest {
    private class Fake(val answers: MutableList<Languages?>, val events: List<Event>, override val problem: String? = null) : SpeechPack.Engine {
        var asked: String? = null; var closed = 0
        override suspend fun languages() = if (answers.size > 1) answers.removeAt(0) else answers[0]
        override fun download(language: String, event: (Event) -> Unit) { asked = language; events.forEach(event) }
        override fun close() { closed++ }
    }
    private val none = Languages(listOf("en-US"), emptyList(), listOf("en-US", "de-AT", "de-DE"))
    private fun run(f: Fake): Firmware.State.Done = runBlocking {
        val p = SpeechPack(this, 50) { f }                      // läuft im selben Faden: Der zweite Tipp kommt sicher, bevor der erste fertig ist
        p.start(); p.start()
        withTimeout(5000) { while (p.state.value !is Firmware.State.Done) delay(5) }
        delay(20); assertEquals(1, f.closed)
        p.state.value as Firmware.State.Done
    }
    private fun check(ok: Boolean, text: String, f: Fake) { val s = run(f); assertEquals(s.text, ok, s.ok); assertTrue(s.text, s.text.contains(text)) }

    @Test fun geladen() { val f = Fake(mutableListOf(none), listOf(Event.Progress(10), Event.Progress(90), Event.Success)); check(true, "installiert", f); assertEquals("de-DE", f.asked) }
    @Test fun schonDa() { val f = Fake(mutableListOf(Languages(listOf("de_DE"), emptyList(), emptyList())), emptyList()); check(true, "installiert", f); assertNull(f.asked) }
    @Test fun andereVariante() { val f = Fake(mutableListOf(Languages(emptyList(), emptyList(), listOf("den", "de-CH"))), listOf(Event.Scheduled)); check(true, "Hintergrund", f); assertEquals("de-CH", f.asked) }
    @Test fun fehler() {
        check(false, "Fehler 12", Fake(mutableListOf(null), listOf(Event.Error(12))))
        check(false, "kein Internet", Fake(mutableListOf(none), listOf(Event.Error(2))))
        check(true, "Hintergrund", Fake(mutableListOf(null), listOf(Event.Error(15))))
        check(false, "Mikrofon", Fake(mutableListOf(none), emptyList(), SpeechPack.MICROPHONE))
    }
    @Test fun stille() {
        check(false, "Spracheinstellungen", Fake(mutableListOf(none), emptyList()))
        check(true, "installiert", Fake(mutableListOf(none, Languages(listOf("de-DE"), emptyList(), emptyList())), emptyList()))
        check(true, "Hintergrund", Fake(mutableListOf(none, Languages(emptyList(), listOf("de-DE"), emptyList())), emptyList()))
    }
}
