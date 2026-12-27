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
        lateinit var handler: Handler
        var subscribed = false                   // die Uhr meldet nur Änderungen
        var sleeping = false
        var mute = false
        fun reset() { links.clear(); closed.clear(); told.clear(); subscribed = false; sleeping = false; mute = false }
        val service = BluetoothGattService(BleLink.UART, 0).apply {
            for (n in listOf(2, 3)) addCharacteristic(BluetoothGattCharacteristic(UUID.fromString("6e40000$n-b5a3-f393-e0a9-e50e24dcca9e"), 0, 0)
                .apply { addDescriptor(BluetoothGattDescriptor(UUID.fromString("00002902-0000-1000-8000-00805f9b34fb"), 0)) })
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
        @Implementation fun getService(id: UUID) = if (id == BleLink.UART) Watch.service else null
        @Implementation fun setCharacteristicNotification(c: BluetoothGattCharacteristic, on: Boolean) = true
        @Implementation fun writeDescriptor(d: BluetoothGattDescriptor, value: ByteArray): Int {
            val on = value[0].toInt() == 1
            Watch.callback(me) { onDescriptorWrite(me, d, 0) }
            if (on && !Watch.subscribed && !Watch.mute) Watch.greet(me)
            Watch.subscribed = on
            return 0
        }
        @Implementation fun writeCharacteristic(c: BluetoothGattCharacteristic, value: ByteArray, type: Int): Int {
            Watch.told += String(value)
            Watch.callback(me) { onCharacteristicWrite(me, c, 0) }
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
            override fun onVoice(packet: ByteArray) {}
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
