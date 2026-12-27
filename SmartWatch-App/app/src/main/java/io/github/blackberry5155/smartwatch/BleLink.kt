package io.github.blackberry5155.smartwatch

import android.annotation.SuppressLint
import android.bluetooth.*
import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import kotlinx.coroutines.*
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.io.ByteArrayOutputStream
import java.util.UUID

/** Bluetooth-Verbindung zur Uhr. Verbindet sich nach jeder Trennung von selbst wieder. */
@SuppressLint("MissingPermission")               // Hub startet die Verbindung erst mit der Berechtigung
class BleLink(private val context: Context, private val scope: CoroutineScope, private val events: Events) {
    interface Events {
        fun onReady()
        fun onLost()
        fun onLine(line: String)
        fun onVoice(packet: ByteArray)
    }

    private val handler = Handler(HandlerThread("ble").apply { start() }.looper)
    private val operation = Mutex()
    @Volatile private var pending: CompletableDeferred<Boolean>? = null
    @Volatile private var gatt: BluetoothGatt? = null
    private var address: String? = null
    private var mtu = 23
    private var session: Job? = null
    private val outgoing = Channel<String>(Channel.UNLIMITED)
    private val received = ByteArrayOutputStream()
    @Volatile private var control: ((String) -> Unit)? = null
    @Volatile var ready = false; private set

    fun connect(address: String) = handler.post {
        close()
        this.address = address
        open(false)
    }
    /** Es eilt (Anruf): sofort suchen statt nebenbei. */
    fun hurry() = handler.post { if (address != null && session == null) { close(); open(false) } }
    /** Die Uhr legt sich schlafen und trennt gleich. Was jetzt kommt, wartet bis zum nächsten Mal. */
    fun rest() { if (ready) { ready = false; events.onLost() } }
    fun disconnect() = handler.post { address = null; close() }

    fun send(line: String) { sendNow(line) }
    /** false, wenn die Uhr gerade nicht verbunden ist. */
    fun sendNow(line: String) = ready && outgoing.trySend(line).isSuccess
    fun fast(on: Boolean) {
        gatt?.requestConnectionPriority(if (on) BluetoothGatt.CONNECTION_PRIORITY_HIGH else BluetoothGatt.CONNECTION_PRIORITY_BALANCED)
    }

    private fun open(automatic: Boolean) {
        val adapter = context.getSystemService(BluetoothManager::class.java).adapter ?: return
        val a = address ?: return
        if (!adapter.isEnabled) return            // geht weiter, sobald Bluetooth eingeschaltet wird
        Log.add("Bluetooth: verbinde${if (automatic) " im Hintergrund" else ""}")
        gatt = adapter.getRemoteDevice(a).connectGatt(context, automatic, callback, BluetoothDevice.TRANSPORT_LE, BluetoothDevice.PHY_LE_1M_MASK, handler)
    }
    private fun close() {
        session?.cancel()
        session = null
        pending?.complete(false)
        gatt?.let { it.disconnect(); it.close() }
        gatt = null
        received.reset()
        control?.invoke("ERR $BROKEN")           // ein laufendes Update muss nicht warten
        if (ready) { ready = false; events.onLost() }
    }

    private suspend fun run(timeout: Long = 10_000, start: (BluetoothGatt) -> Boolean): Boolean = operation.withLock {
        val g = gatt ?: return false
        val done = CompletableDeferred<Boolean>()
        pending = done
        if (!start(g)) return false
        withTimeoutOrNull(timeout) { done.await() } ?: false
    }
    private suspend fun write(c: BluetoothGattCharacteristic, data: ByteArray, type: Int) = run {
        it.writeCharacteristic(c, data, type) == BluetoothStatusCodes.SUCCESS
    }
    private suspend fun listen(c: BluetoothGattCharacteristic): Boolean {
        val g = gatt ?: return false
        g.setCharacteristicNotification(c, true)
        val d = c.getDescriptor(CONFIG) ?: return false
        return run { it.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS }
    }

    private suspend fun setUp(g: BluetoothGatt) {
        // Android merkt sich die Dienste der Uhr. Nach einer neuen Firmware (auch per Kabel) stimmen sie nicht mehr,
        // und Befehle landen am falschen Ort. Darum jedes Mal neu lesen.
        val forgotten = runCatching { BluetoothGatt::class.java.getMethod("refresh").invoke(g) }.getOrNull() == true
        if (!forgotten) Log.add("Bluetooth: gemerkte Dienste liessen sich nicht löschen")
        delay(500)
        run { it.requestMtu(247) }
        if (!run(20_000) { it.discoverServices() }) return retry(g, "Dienste nicht gefunden")
        val uart = g.getService(UART)
        val rx = uart?.getCharacteristic(RX)
        val tx = uart?.getCharacteristic(TX)
        if (rx == null || tx == null) return retry(g, "keine SmartWatch")
        uart.getCharacteristic(VOICE)?.let { listen(it) }        // fehlt bei alter Firmware
        while (outgoing.tryReceive().isSuccess) Unit             // Reste der letzten Verbindung
        ready = true
        if (!listen(tx)) return retry(g, "Uhr antwortet nicht")      // danach begrüsst uns die Uhr
        events.onReady()
        for (first in outgoing) {
            val text = StringBuilder(first)
            while (text.length < 2000) text.append(outgoing.tryReceive().getOrNull() ?: break)
            for (part in text.toString().toByteArray(Charsets.US_ASCII).asList().chunked(mtu - 3))
                if (!write(rx, part.toByteArray(), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)) return retry(g, "Schreiben fehlgeschlagen")
        }
    }
    private fun retry(g: BluetoothGatt, why: String) {
        handler.post {
            if (g !== gatt) return@post           // schon getrennt, der nächste Versuch läuft
            Log.add("Bluetooth: $why")
            close()
            handler.postDelayed({ if (gatt == null) open(true) }, 2000)
        }
    }

    /** Überträgt eine geprüfte Firmware. Gegenstück: ota.cpp */
    suspend fun update(image: ByteArray, waiting: () -> Unit, progress: (Float) -> Unit) {
        val service = gatt?.getService(OTA) ?: error("Die Uhr ist nicht verbunden.")
        val ctrl = service.getCharacteristic(OTA_CTRL)
        val data = service.getCharacteristic(OTA_DATA)
        val answers = Channel<String>(Channel.UNLIMITED)
        control = { answers.trySend(it) }
        try {
            if (!listen(ctrl)) {
                Log.add("Update: Anmeldung abgelehnt, noch ein Versuch")
                delay(1000)
                if (!listen(ctrl)) error("Die Uhr nimmt das Update nicht an. $RETRY (1)")
            }
            suspend fun command(text: String) {
                if (!write(ctrl, text.toByteArray(), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)) error(BROKEN)
            }
            // Die Uhr nimmt erst etwas an, wenn dort bestätigt wurde
            val started = withTimeoutOrNull(120_000) {
                while (true) {
                    command("BEGIN ${image.size}")
                    val answer = withTimeoutOrNull(15_000) { answers.receive() } ?: error("Die Uhr antwortet nicht. $RETRY (2)")
                    if (answer == "OK 0") break
                    if ("nicht offen" !in answer) error(answer.removePrefix("ERR "))
                    waiting()
                    delay(1500)
                }
            }
            if (started == null) error("An der Uhr wurde das Update nicht bestätigt.")
            fast(true)
            val chunk = minOf(mtu - 3, 244)
            var sent = 0
            while (sent < image.size) {
                // Die Uhr bestätigt jeweils nach mindestens 4096 Bytes
                val stop = minOf(sent + (4096 + chunk - 1) / chunk * chunk, image.size)
                while (sent < stop) {
                    val end = minOf(sent + chunk, stop)
                    if (!write(data, image.copyOfRange(sent, end), BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)) error(BROKEN)
                    sent = end
                }
                val answer = withTimeoutOrNull(20_000) { answers.receive() } ?: error("Die Uhr antwortet nicht mehr.")
                if (answer != "OK $sent") error(answer.removePrefix("ERR "))
                progress(sent.toFloat() / image.size)
            }
            command("END")
            val answer = withTimeoutOrNull(30_000) { answers.receive() } ?: error("Die Uhr hat das Ende nicht bestätigt.")
            if (answer != "DONE") error(answer.removePrefix("ERR "))
        } finally {
            control = null
            fast(false)
        }
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, state: Int) {
            if (g !== gatt) return
            if (state == BluetoothProfile.STATE_CONNECTED) {
                Log.add("Bluetooth: verbunden")
                mtu = 23
                session = scope.launch { setUp(g) }
            } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                Log.add("Bluetooth: getrennt ($status)")
                close()
                handler.postDelayed({ if (gatt == null) open(true) }, 1000)
            }
        }
        override fun onMtuChanged(g: BluetoothGatt, value: Int, status: Int) {
            if (g !== gatt) return
            if (status == BluetoothGatt.GATT_SUCCESS) mtu = value
            pending?.complete(true)
        }
        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) { if (g === gatt) pending?.complete(status == BluetoothGatt.GATT_SUCCESS) }
        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) { if (g === gatt) pending?.complete(status == BluetoothGatt.GATT_SUCCESS) }
        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) { if (g === gatt) pending?.complete(status == BluetoothGatt.GATT_SUCCESS) }
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (g !== gatt) return
            when (c.uuid) {
                VOICE -> events.onVoice(value)
                OTA_CTRL -> control?.invoke(String(value))
                TX -> for (b in value) {
                    if (b != '\n'.code.toByte()) { if (received.size() < 20_000) received.write(b.toInt()); continue }
                    val line = received.toString("UTF-8").trim()
                    received.reset()
                    if (line.isNotEmpty()) events.onLine(line)
                }
            }
        }
    }

    companion object {
        private const val BROKEN = "Die Verbindung zur Uhr ist abgebrochen."
        private const val RETRY = "Schalte Bluetooth am Handy aus und wieder ein und versuche es noch einmal."
        val UART: UUID = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e")
        private val RX = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e")
        private val TX = UUID.fromString("6e400003-b5a3-f393-e0a9-e50e24dcca9e")
        private val OTA = UUID.fromString("7a1e0001-5b0e-4c2a-9c3f-2f6b1d9e4a10")
        private val OTA_CTRL = UUID.fromString("7a1e0002-5b0e-4c2a-9c3f-2f6b1d9e4a10")
        private val OTA_DATA = UUID.fromString("7a1e0003-5b0e-4c2a-9c3f-2f6b1d9e4a10")
        private val VOICE = UUID.fromString("7a1e0004-5b0e-4c2a-9c3f-2f6b1d9e4a10")
        private val CONFIG = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
