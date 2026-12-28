package io.github.blackberry5155.smartwatch

import android.app.Application
import androidx.test.core.app.ApplicationProvider
import kotlinx.coroutines.*
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.shadows.ShadowMediaPlayer
import org.robolectric.shadows.util.DataSource
import java.io.File

@RunWith(RobolectricTestRunner::class)
class WatchFilesTest {
    private val app: Application = ApplicationProvider.getApplicationContext()
    private class Card : WatchFiles.Link {
        override var ready = true
        val files = sortedMapOf<String, ByteArray>()
        val told = mutableListOf<String>()
        val gets = mutableListOf<Long>()
        var breakAt = -1
        override suspend fun list(folder: String) = files.filterKeys { it.substringBeforeLast('/').ifEmpty { "/" } == folder }.map { "F\t${it.value.size}\t1\t${it.key.substringAfterLast('/')}\n" }.joinToString("")
        override suspend fun get(path: String, from: Long, store: (ByteArray) -> Unit, progress: (Long, Long) -> Unit): Boolean {
            gets += from
            val all = files[path] ?: error("Die Datei gibt es nicht mehr.")
            if (breakAt >= 0) { store(all.copyOfRange(from.toInt(), breakAt)); breakAt = -1; error("Die Verbindung zur Uhr ist abgebrochen.") }
            val half = (from.toInt() + all.size + 1) / 2           // einmal für etwas anderes Platz machen
            if (from == 0L && all.size > 1) { store(all.copyOfRange(0, half)); progress(half.toLong(), all.size.toLong()); return false }
            store(all.copyOfRange(from.toInt(), all.size)); progress(all.size.toLong(), all.size.toLong())
            return true
        }
        override suspend fun put(path: String, bytes: ByteArray, progress: (Float) -> Unit) { files[path] = bytes }
        override suspend fun delete(path: String) { files.remove(path) ?: error("Die Datei gibt es nicht mehr.") }
        override fun tell(text: String) { told += text }
    }
    private val card = Card()
    private val player = Player(app)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private val files = WatchFiles(app, scope, card, player)
    private val state get() = files.state.value
    private fun settle() {
        repeat(500) { shadowOf(android.os.Looper.getMainLooper()).idle(); if (it > 3 && scope.coroutineContext[Job]!!.children.none()) return; Thread.sleep(10) }
        fail("wird nicht fertig")
    }

    @Test fun durchsehen() {
        card.files["/a.txt"] = "Grüezi".toByteArray(); card.files["/Musik/x.mp3"] = ByteArray(9)
        files.open(); settle()
        assertEquals(listOf(WatchFile("/a.txt", false, 7, 1)), state.files)
        files.choose(state.files!![0]); files.show(state.file!!); settle()
        assertEquals("Grüezi", (state.look as WatchFiles.Look.Text).text); assertNull(state.work)
        assertEquals(listOf(0L, 4L), card.gets)
        files.save(state.file!!); settle(); assertEquals("liegt schon da", 2, card.gets.size)
        files.back(); assertNull(state.file)
        files.choose(WatchFile("/Musik", true)); settle(); assertEquals("/Musik/x.mp3", state.files!!.single().path)
        files.back(); settle(); assertEquals("/", state.folder); files.back(); assertFalse(state.shown)
        files.open(); settle(); files.upload("A.TXT") { ByteArray(3) }; settle()
        assertEquals(setOf("/a.txt", "/A (2).TXT", "/Musik/x.mp3"), card.files.keys); assertEquals(2, state.files!!.size)
        files.choose(WatchFile("/a.txt", false, 7, 1)); files.delete(state.file!!); settle(); assertEquals("/A (2).TXT", state.files!!.single().path); assertNull(state.file)
        card.ready = false; files.reload(); settle(); assertTrue(state.error!!, state.error!!.contains("nicht verbunden"))
    }
    @Test fun abspielen() {
        val song = ByteArray(1000) { it.toByte() }
        card.files["/s.mp3"] = song
        ShadowMediaPlayer.setMediaInfoProvider { ShadowMediaPlayer.MediaInfo(5000, 0) }
        card.breakAt = 300
        val f = WatchFile("/s.mp3", false, 1000, 7)
        files.fromWatch("play", f); settle()
        assertEquals("Die Verbindung zur Uhr ist abgebrochen.", card.told.last()); assertNull(player.state.value)
        files.fromWatch("play", f); settle()
        assertEquals(listOf(0L, 300L), card.gets)
        assertArrayEquals(song, files.local(f)!!.readBytes())
        assertEquals(Player.State("s", true), player.state.value); assertTrue(card.told.last().startsWith("Spielt am Handy"))
        player.toggle(); assertFalse(player.state.value!!.playing); player.toggle(); assertTrue(player.state.value!!.playing)
        assertNotNull(player.notification())
        player.stop(); assertNull(player.state.value)
        files.fromWatch("play", WatchFile("/weg.mp3", false, 5)); settle(); assertEquals("Die Datei gibt es nicht mehr.", card.told.last())
    }
    @Test fun `Namen von der Uhr`() {
        val (list, more) = WatchFile.parse("/a", "D\tB\nF\t5\t0\tc d.txt\nF\tx\t0\te\nMüll\nM\n")
        assertEquals(listOf("/a/B", "/a/c d.txt"), list.map { it.path }); assertTrue(more)
        assertEquals("b (3).jpg", WatchFile.free("b.jpg", listOf("B.JPG", "b (2).jpg")))
        assertEquals("_._x", WatchFile.free("/../x", emptyList())); assertEquals("Datei", WatchFile.free("..", emptyList()))
        assertTrue(WatchFile.free("ü".repeat(300) + ".jpeg", emptyList()).run { toByteArray().size <= 106 && endsWith(".jpeg") })
        card.files["/../../x"] = byteArrayOf(1)
        val f = WatchFile("/../../x", false, 1); files.fromWatch("save", f); settle()
        assertTrue(files.local(f)!!.canonicalPath.startsWith(File(app.cacheDir, "uhr").canonicalPath + "/"))
        assertEquals("ä€", WatchFiles.text("ä€".toByteArray())); assertEquals("ä", WatchFiles.text("ä€".toByteArray().copyOf(4), true))
        assertEquals("ä b", WatchFiles.text(byteArrayOf(0xE4.toByte(), 32, 98))); assertNull(WatchFiles.text(byteArrayOf(65, 0, 66)))
        val raw = File(app.cacheDir, "b.565").apply { writeBytes(Pictures(app).pixels("d0000001")) }
        assertEquals(410, (WatchFiles.look(raw, WatchFile("/b.565")) as WatchFiles.Look.Picture).bitmap.width)
    }
    @Test fun `Liste der Apps von der Uhr`() {
        fun one(id: String, name: String, path: String = "") = """{"id":"$id","n":"$name","a":"Text","c":"FF8800","p":"$path"}"""
        fun list(vararg a: String) = org.json.JSONObject("""{"t":"apps","r":"abc12345","v":[${a.joinToString(",")}]}""")
        val ends = one("more", "Mehr") + "," + one("settings", "Optionen")
        val store = app.getSharedPreferences("apps", 0).apply { edit().clear().commit() }
        try {
            WatchApp.fromWatch = null
            val apps = WatchApps(store); assertEquals("", apps.mark); assertFalse(WatchApp.fits("herz", "2.16.0").let { WatchApp.of("herz") != null })
            // Unbrauchbares ändert nichts
            apps.report(list(one("herz", "Herz"))); apps.report(org.json.JSONObject("{}")); assertNull(WatchApp.fromWatch); assertEquals("", apps.mark)
            apps.report(list(one("music", "Musik"), one("herz", "Herz", "M4,12h16"), one("kaputt", "Kaputt", "M4,12h1x!6"), one("Böse/..", "X"), one("leer", ""), one("herz", "Doppelt"), "7", ends))
            assertEquals(listOf("music", "herz", "kaputt", "more", "settings"), WatchApp.ALL.map { it.id }); assertEquals("abc12345", apps.mark)
            val heart = WatchApp.of("herz")!!; assertEquals("Herz", heart.name); assertEquals(0xFF8800, heart.color); assertNotNull(heart.drawn); assertEquals(0, heart.icon)
            assertNull(WatchApp.of("kaputt")!!.drawn); assertEquals(R.drawable.ic_app_music, WatchApp.of("music")!!.icon); assertTrue(WatchApp.fits("herz", "9.0.0"))
            assertEquals(listOf("herz", "more", "settings"), WatchApp.add(listOf("more", "settings"), "herz"))
            // Bleibt nach einem Neustart der Handy-App; eine ältere Firmware oder eine andere Uhr vergisst die Liste
            WatchApp.fromWatch = null; assertEquals("abc12345", WatchApps(store).mark); assertNotNull(WatchApp.of("herz"))
            apps.firmware("2.17.0"); assertNotNull(WatchApp.of("herz")); apps.firmware("2.16.0"); assertNull(WatchApp.of("herz")); assertEquals("", apps.mark); assertEquals("", WatchApps(store).mark)
            // Eine Sicherung behält Apps, die gerade niemand kennt
            assertEquals(listOf("herz", "more", "settings"), Look(apps = listOf("herz", "herz", "../x", "more")).clean().apps)
        } finally { WatchApp.fromWatch = null }
    }
    @Test fun `Neue App nur mit passender Firmware`() {
        assertFalse(WatchApp.fits("draw", "2.9.0")); assertTrue(WatchApp.fits("draw", "2.10.0")); assertFalse(WatchApp.fits("web", "2.12.0")); assertTrue(WatchApp.fits("web", "2.13.0")); assertFalse(WatchApp.fits("recorder", "2.15.2")); assertTrue(WatchApp.fits("recorder", "2.16.0")); assertFalse(WatchApp.fits("files", "2.7.5")); assertTrue(WatchApp.fits("files", "2.8.0")); assertTrue(WatchApp.fits("timers", "2.6.0")); assertFalse(WatchApp.fits("timers", "2.5.0")); assertTrue(WatchApp.fits("calc", "2.5.0"))
    }
}
