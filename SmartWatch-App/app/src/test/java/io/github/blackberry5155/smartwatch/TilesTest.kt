package io.github.blackberry5155.smartwatch

import kotlinx.coroutines.*
import org.junit.After
import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.util.concurrent.*
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(application = android.app.Application::class)
class TilesTest {
    private val main = Executors.newSingleThreadExecutor().asCoroutineDispatcher()
    private val scope = CoroutineScope(SupervisorJob() + main)
    private val folder = File.createTempFile("karte", "").apply { delete() }
    private val loads = CopyOnWriteArrayList<MapTile>()
    private val sent = CopyOnWriteArrayList<MapTile>()
    private val told = CopyOnWriteArrayList<String>()
    private var fail: Exception? = null
    private var gate = CountDownLatch(0)
    private val png = byteArrayOf(0x89.toByte(), 'P'.code.toByte(), 'N'.code.toByte(), 'G'.code.toByte()) + ByteArray(50)
    private var body = png
    private val tiles = Tiles(folder, scope, { t -> loads += t; if (t.x == 9) gate.await(); fail?.let { throw it }; body }, { some -> sent += some.map { it.first } }, { told += it })
    private fun ask(s: String) = runBlocking { withContext(main) { tiles.ask(s) } }
    private fun until(done: () -> Boolean) { repeat(500) { if (done()) return; Thread.sleep(10) }; fail("geladen $loads, geschickt $sent, gesagt $told") }
    @After fun end() { gate.countDown(); scope.cancel(); main.close(); folder.deleteRecursively() }

    @Test fun `Nur gültige, höchstens vier`() {
        assertEquals(listOf(MapTile(1, 0, 1)), MapTile.list("1/0/1 1/2/0 19/0/0 x 1/0 1/-1/0 1/0/1"))
        assertEquals(4, MapTile.list((0..9).joinToString(" ") { "5/$it/0" }).size)
        ask("quatsch"); Thread.sleep(100); assertTrue(loads.isEmpty() && told.isEmpty())
    }
    @Test fun `Kommt beim zweiten Mal aus dem Speicher`() {
        ask("5/1/1 5/2/1"); until { sent.size == 2 }
        ask("5/1/1"); until { sent.size == 3 }
        assertEquals(2, loads.size); assertTrue(told.isEmpty())
        File(folder, "5_1_1.png").setLastModified(1000); fail = java.net.UnknownHostException()
        ask("5/1/1"); until { sent.size == 4 }; assertTrue(told.isEmpty())          // lieber veraltet als nichts
    }
    @Test fun `Ohne Internet und mit falscher Antwort`() {
        fail = java.net.UnknownHostException(); ask("5/1/1"); until { told.size == 1 }; assertTrue("Internet" in told[0])
        fail = null; body = "<html>Anmeldung im Hotel</html>".toByteArray(); ask("5/1/1"); until { told.size == 2 }; assertTrue(sent.isEmpty())
        body = png; ask("5/1/1"); until { sent.size == 1 }
    }
    @Test fun `Eine neue Bitte wartet nicht auf die alte`() {
        gate = CountDownLatch(1)
        ask("5/9/1"); until { loads.size == 1 }
        ask("5/3/1"); until { sent == listOf(MapTile(5, 3, 1)) }
        gate.countDown(); ask("5/9/1"); until { sent.size == 2 }; assertTrue(told.isEmpty())
    }
}
