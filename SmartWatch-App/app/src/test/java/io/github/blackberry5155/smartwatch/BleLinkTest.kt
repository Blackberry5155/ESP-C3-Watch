package io.github.blackberry5155.smartwatch

import android.app.Application
import android.bluetooth.*
import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.test.core.app.ApplicationProvider
import kotlinx.coroutines.*
import org.junit.After
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements
import org.robolectric.annotation.RealObject
import org.robolectric.shadow.api.Shadow
import java.time.Duration
import java.util.UUID
import java.util.concurrent.CopyOnWriteArrayList

/** Eine nachgebaute Uhr ohne Kopplung (wie Firmware vor 2.2.0). Prüft, ob die App immer weiss, wie es der Uhr geht. */
@RunWith(RobolectricTestRunner::class)
@Config(application = Application::class, shadows = [BleLinkTest.Device::class, BleLinkTest.Gatt::class])
class BleLinkTest {
    object Watch {
        val links = CopyOnWriteArrayList<Triple<BluetoothGatt, BluetoothGattCallback, Boolean>>()
        val closed = CopyOnWriteArrayList<BluetoothGatt>()
        val told = CopyOnWriteArrayList<String>()
        val orders = CopyOnWriteArrayList<String>()
        lateinit var handler: Handler
        var subscribed = false                   // die Uhr meldet nur Änderungen
        var sleeping = false
        var mute = false
        fun reset() { links.clear(); closed.clear(); told.clear(); orders.clear(); subscribed = false; sleeping = false; mute = false; card.clear(); lose = 0 }
        val service = BluetoothGattService(BleLink.UART, 0).apply {
            for (n in listOf(2, 3)) addCharacteristic(BluetoothGattCharacteristic(UUID.fromString("6e40000$n-b5a3-f393-e0a9-e50e24dcca9e"), 0, 0)
                .apply { addDescriptor(BluetoothGattDescriptor(UUID.fromString("00002902-0000-1000-8000-00805f9b34fb"), 0)) })
        }
        private fun part(n: Int) = BluetoothGattCharacteristic(UUID.fromString("7a1e000$n-5b0e-4c2a-9c3f-2f6b1d9e4a10"), 0, 0).apply { addDescriptor(BluetoothGattDescriptor(UUID.fromString("00002902-0000-1000-8000-00805f9b34fb"), 0)) }
        val voice = part(4)
        val control = part(2)
        val bulk = BluetoothGattService(UUID.fromString("7a1e0001-5b0e-4c2a-9c3f-2f6b1d9e4a10"), 0).apply { addCharacteristic(control); addCharacteristic(part(3)) }
        init { service.addCharacteristic(voice) }
        // Die SD-Karte, Gegenstück: transfer.cpp
        val card = java.util.concurrent.ConcurrentHashMap<String, ByteArray>()
        var lose = 0                             // das wievielte Datenpaket verloren geht
        private var sending: ByteArray? = null
        private var at = 0
        private var acked = 0
        private var name = ""
        private var got = java.io.ByteArrayOutputStream()
        private var size = -1
        private var stored = 0
        fun answer(g: BluetoothGatt, text: String) = callback(g) { onCharacteristicChanged(g, control, text.toByteArray()) }
        fun write(g: BluetoothGatt, c: BluetoothGattCharacteristic, bytes: ByteArray) {
            if (c.uuid != control.uuid) {
                got.write(bytes)
                if (got.size() - stored >= 4096 || got.size() == size) { stored = got.size(); answer(g, "OK $stored") }
                return
            }
            val p = String(bytes).split(' ', limit = 3)
            when (p[0]) {
                "LIST" -> { sending = card.keys.sorted().joinToString("") { "F\t${card[it]!!.size}\t0\t${it.drop(1)}\n" }.toByteArray(); at = 0; acked = 0; answer(g, "SIZE ${sending!!.size}") }
                "GET" -> card[p[2]].let { if (it == null) answer(g, "ERR Die Datei gibt es nicht mehr") else { sending = it; at = p[1].toInt(); acked = at; answer(g, "SIZE ${it.size}") } }
                "ACK" -> acked = p[1].toInt()
                "STOP" -> { sending = null; size = -1 }
                "PIC" -> if (p[1] != "7") answer(g, "ERR Das Foto ist an der Uhr nicht mehr offen") else { got.reset(); stored = 0; size = p[2].toInt(); name = "foto"; answer(g, "OK 0") }
                "MAP" -> { got.reset(); stored = 0; size = p[2].split(' ').last().toInt(); name = "${p[1]} ${p[2]}"; answer(g, "OK 0") }
                "PUT" -> { got.reset(); stored = 0; size = p[1].toInt(); name = p[2]; answer(g, "OK 0") }
                "END" -> { card[name] = got.toByteArray(); answer(g, "DONE") }
                "DEL" -> answer(g, if (card.remove(p[1]) == null) "ERR Die Datei gibt es nicht mehr" else "DONE")
            }
            val all = sending ?: return
            while (at < all.size && at < acked + 48 * 1024) {
                val n = minOf(240, all.size - at)
                val packet = java.nio.ByteBuffer.allocate(4 + n).order(java.nio.ByteOrder.LITTLE_ENDIAN).putInt(at or Int.MIN_VALUE).put(all, at, n).array()
                if (--lose != 0) callback(g) { onCharacteristicChanged(g, voice, packet) }
                at += n
            }
        }
        fun callback(g: BluetoothGatt, what: BluetoothGattCallback.() -> Unit) { links.firstOrNull { it.first === g }?.let { l -> handler.post { l.second.what() } } }
        fun say(g: BluetoothGatt, line: String) = callback(g) { onCharacteristicChanged(g, service.characteristics[1], "$line\r\n".toByteArray()) }
        fun greet(g: BluetoothGatt) = say(g, """{"t":"ver","app":"2.4.0"${if (sleeping) ",\"sleep\":true" else ""}}""")
        fun link(up: Boolean) { val g = links.last().first; if (!up) subscribed = false; callback(g) { onConnectionStateChange(g, 0, if (up) BluetoothProfile.STATE_CONNECTED else BluetoothProfile.STATE_DISCONNECTED) } }
    }
    @Implements(BluetoothDevice::class) class Device : org.robolectric.shadows.ShadowBluetoothDevice() {
        @RealObject lateinit var me: BluetoothDevice
        @Implementation override fun connectGatt(c: Context, automatic: Boolean, back: BluetoothGattCallback, transport: Int, phy: Int, handler: Handler): BluetoothGatt {
            Watch.handler = handler
            val g = Shadow.newInstanceOf(BluetoothGatt::class.java)
            (Shadow.extract(g) as Gatt).owner = me
            Watch.links += Triple(g, back, automatic)
            return g
        }
    }
    @Implements(BluetoothGatt::class) class Gatt {
        @RealObject lateinit var me: BluetoothGatt
        lateinit var owner: BluetoothDevice
        @Implementation fun getDevice() = owner
        @Implementation fun refresh() = true
        @Implementation fun requestConnectionPriority(p: Int) = true
        @Implementation fun requestMtu(n: Int): Boolean { Watch.callback(me) { onMtuChanged(me, n, 0) }; return true }
        @Implementation fun discoverServices(): Boolean { Watch.callback(me) { onServicesDiscovered(me, 0) }; return true }
        @Implementation fun getService(id: UUID) = if (id == BleLink.UART) Watch.service else if (id == Watch.bulk.uuid) Watch.bulk else null
        @Implementation fun setCharacteristicNotification(c: BluetoothGattCharacteristic, on: Boolean) = true
        @Implementation fun writeDescriptor(d: BluetoothGattDescriptor, value: ByteArray): Int {
            val on = value[0].toInt() == 1
            Watch.callback(me) { onDescriptorWrite(me, d, 0) }
            if (d.characteristic !== Watch.service.characteristics[1]) return 0
            if (on && !Watch.subscribed && !Watch.mute) Watch.greet(me)
            Watch.subscribed = on
            return 0
        }
        @Implementation fun writeCharacteristic(c: BluetoothGattCharacteristic, value: ByteArray, type: Int): Int {
            val mine = c.uuid.toString().startsWith("6e40")
            if (mine) Watch.told += String(value) else if (c.uuid == Watch.control.uuid) Watch.orders += String(value)
            Watch.callback(me) { onCharacteristicWrite(me, c, 0) }
            if (!mine) Watch.write(me, c, value)
            return 0
        }
        @Implementation fun disconnect() {}
        @Implementation fun close() { Watch.closed += me }
    }

    private val app: Application = ApplicationProvider.getApplicationContext()
    private val events = CopyOnWriteArrayList<String>()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val ble: BleLink
    init {
        Watch.reset()
        shadowOf(app.getSystemService(BluetoothManager::class.java).adapter).setEnabled(true)
        ble = BleLink(app, scope, WatchKeys(app.getSharedPreferences("k", 0)), object : BleLink.Events {
            override fun onReady() { events += "da" }
            override fun onLost() { events += "weg" }
            override fun onLine(line: String) { events += if ("sleep" in line) "kurz" else Regex("\"t\":\"(\\w+)").find(line)!!.groupValues[1] }
            override fun onVoice(packet: ByteArray) { events += "ton" }
            override fun onTrust(trust: Trust) {}
        })
        ble.connect("AA:BB:CC:DD:EE:FF")
        until { Watch.links.size == 1 }
    }
    @After fun end() { scope.cancel() }

    private fun until(seconds: Int = 5, done: () -> Boolean) {
        repeat(seconds * 100) { if (done()) return; Thread.sleep(10) }
        fail("Nicht passiert: $events, ${Watch.links.size} Verbindungen")
    }
    /** Lässt die Uhr des Bluetooth-Threads weiterlaufen. */
    private fun pass(ms: Long) { shadowOf(Watch.handler.looper).idleFor(Duration.ofMillis(ms)) }

    @Test fun normal() {
        Watch.link(true)
        until { "ver" in events }
        assertEquals(listOf("da", "ver"), events)
        val long = "x".repeat(3000)
        ble.send(long)
        until { Watch.told.joinToString("") == long }
        assertTrue(Watch.told.all { it.length <= 244 })
    }
    private fun ready() { Watch.link(true); until { "ver" in events } }
    private val song = ByteArray(200_000) { (it * 31 + it / 977).toByte() }
    private suspend fun load(path: String, from: Int = 0): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        var last = 0L
        while (!ble.get(path, from + out.size().toLong(), out::write) { have, all -> assertTrue(have >= last && all == song.size.toLong()); last = have }) Unit
        return out.toByteArray()
    }
    @Test fun dateien() = runBlocking {
        ready()
        Watch.card["/a.mp3"] = song; Watch.card["/über uns.txt"] = "hallo".toByteArray(); Watch.card["/leer"] = ByteArray(0)
        assertEquals("F\t200000\t0\ta.mp3\nF\t0\t0\tleer\nF\t5\t0\tüber uns.txt\n", ble.list("/"))
        assertArrayEquals(song, load("/a.mp3"))
        assertEquals("ACK 200000", Watch.orders.last())
        assertArrayEquals("weiter, wo es aufhörte", song.copyOfRange(150_001, 200_000), load("/a.mp3", 150_001))
        ble.get("/leer", 0, { fail("nichts zu lesen") }) { _, _ -> }
        assertEquals("Die Datei gibt es nicht mehr.", runCatching { load("/weg") }.exceptionOrNull()!!.message)
        ble.put("/neu.bin", song) {}
        assertArrayEquals(song, Watch.card["/neu.bin"])
        ble.put("/null", ByteArray(0)) {}; assertEquals(0, Watch.card["/null"]!!.size)
        ble.delete("/neu.bin"); assertFalse(Watch.card.containsKey("/neu.bin"))
        assertNotNull(runCatching { ble.delete("/neu.bin") }.exceptionOrNull())
        Watch.callback(Watch.links.last().first) { onCharacteristicChanged(Watch.links.last().first, Watch.voice, byteArrayOf(1, 0, 0, 0, 5)) }
        until { "ton" in events }
    }
    @Test fun foto() = runBlocking {
        ready()
        ble.photo(7, song.copyOf(30_001)); assertArrayEquals(song.copyOf(30_001), Watch.card["foto"])
        assertEquals("Das Foto ist an der Uhr nicht mehr offen.", runCatching { ble.photo(8, song) }.exceptionOrNull()!!.message)
        ble.photo(7, song.copyOf(500)); assertEquals(500, Watch.card["foto"]!!.size)
    }
    @Test fun kartenbilder() = runBlocking {
        ready()
        val a = song.copyOf(9_000); val b = song.copyOfRange(9_000, 9_300)
        ble.tiles(listOf(MapTile(16, 34122, 23064) to a, MapTile(17, 1, 2) to b))
        assertArrayEquals(a, Watch.card["16 34122 23064 9000"]); assertArrayEquals(b, Watch.card["17 1 2 300"])
    }
    @Test fun verlorenesPaket() = runBlocking {
        ready()
        Watch.card["/a.mp3"] = song
        Watch.lose = 100
        assertArrayEquals(song, load("/a.mp3"))
        assertEquals(2, Watch.orders.count { it.startsWith("GET ") })
        Watch.lose = 1
        assertEquals("F\t200000\t0\ta.mp3\n", ble.list("/"))       // das letzte Paket fehlt: nach 8 Sekunden nochmals
    }
    @Test fun ordnerHatVorrang() = runBlocking {
        ready()
        Watch.card["/a.mp3"] = song
        var list = ""
        val out = java.io.ByteArrayOutputStream()
        var other: Job? = null
        var parts = 1
        while (!ble.get("/a.mp3", out.size().toLong(), { out.write(it); Thread.sleep(1); if (other == null) other = scope.launch { list = ble.list("/") } }) { _, _ -> }) parts++
        other!!.join()
        assertArrayEquals(song, out.toByteArray())
        assertTrue(list.isNotEmpty()); assertEquals(2, parts)
    }
    @Test fun abbrechen() = runBlocking {
        ready()
        Watch.card["/a.mp3"] = song
        val job = scope.launch { ble.get("/a.mp3", 0, { Thread.sleep(2) }) { _, _ -> } }
        until { Watch.orders.any { it.startsWith("ACK") } }
        job.cancelAndJoin()
        assertEquals("STOP", Watch.orders.last())
        assertArrayEquals(song, load("/a.mp3"))
        // bricht die Verbindung ab, wartet niemand
        val lost = scope.async { runCatching { ble.get("/a.mp3", 0, { Thread.sleep(2) }) { _, _ -> } }.exceptionOrNull()?.message }
        until { Watch.orders.last().startsWith("ACK 1") }
        Watch.link(false)
        assertEquals("Die Verbindung zur Uhr ist abgebrochen.", withTimeout(5000) { lost.await() })
    }
    @Test fun schlafUndAufwachen() {
        Watch.sleeping = true
        Watch.link(true)
        until { "kurz" in events }
        val old = Watch.links.last().first
        Watch.say(old, """{"t":"nap"}""")
        until { "weg" in events }
        assertFalse(ble.sendNow("zu spät"))
        Watch.link(false)
        pass(400)
        assertEquals(2, Watch.links.size)
        assertTrue("im Hintergrund", Watch.links.last().third)
        // Uhr geht an. Was die alte Verbindung noch meldet, darf die neue nicht stören
        events.clear(); Watch.sleeping = false
        Watch.link(true)
        until { "ver" in events }
        Watch.say(old, """{"t":"nap"}""")
        pass(3000)
        assertEquals(listOf("da", "ver"), events)
        assertTrue(ble.ready)
    }
    @Test fun trennungFehlt() {
        Watch.link(true)
        until { "ver" in events }
        Watch.say(Watch.links.last().first, """{"t":"nap"}""")
        until { "weg" in events }
        pass(2500)
        assertEquals(2, Watch.links.size)
        assertEquals(1, Watch.closed.size)
    }
    @Test fun uhrMerktNichtsVonDerUnterbrechung() {
        Watch.subscribed = true                  // für die Uhr sind wir noch da: keine Begrüssung
        Watch.link(true)
        until(8) { "ver" in events }
        assertEquals(listOf("da", "ver"), events)
        assertEquals(1, Watch.links.size)
    }
    @Test fun keineBegruessung() {
        Watch.mute = true
        Watch.link(true)
        until(15) { "weg" in events }
        assertFalse(ble.ready)
        pass(2500)
        assertEquals(2, Watch.links.size)
    }
    @Test fun appBleibtOffen() {
        ble.visible(true)
        repeat(3) { n ->
            pass(20_000)                         // länger, als hurry() allein gilt
            Watch.link(false)
            pass(400)
            assertEquals(n + 2, Watch.links.size)
            assertFalse("mit voller Kraft", Watch.links.last().third)
        }
        ble.visible(false)
        pass(20_000)
        Watch.link(false)
        pass(400)
        assertTrue("wieder nebenbei", Watch.links.last().third)
    }
    @Test fun appGeoeffnet() {
        Watch.link(false)
        pass(400)
        assertTrue(Watch.links.last().third)
        ble.hurry()
        until { Watch.links.size == 3 }
        assertFalse("mit voller Kraft", Watch.links.last().third)
        ble.hurry(); pass(10)
        assertEquals("sucht schon", 3, Watch.links.size)
        Watch.link(true)
        until { "ver" in events }
        ble.hurry(); pass(10)
        assertEquals(3, Watch.links.size)
        assertTrue(ble.ready)
    }
}
