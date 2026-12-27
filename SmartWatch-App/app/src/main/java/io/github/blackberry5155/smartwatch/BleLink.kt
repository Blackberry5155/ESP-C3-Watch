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
import java.security.SecureRandom
import java.util.UUID

/** Bluetooth-Verbindung zur Uhr. Verbindet sich nach jeder Trennung von selbst wieder. */
@SuppressLint("MissingPermission")               // Hub startet die Verbindung erst mit der Berechtigung
class BleLink(private val context: Context, private val scope: CoroutineScope, private val keys: WatchKeys, private val events: Events) {
    interface Events {
        fun onReady()
        fun onLost()
        fun onLine(line: String)
        fun onVoice(packet: ByteArray)
        fun onTrust(trust: Trust)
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
    @Volatile private var answer: ByteArray? = null
    // Kopplung
    @Volatile private var mayPair = false        // der Nutzer hat gerade auf Koppeln getippt
    @Volatile private var checking = false       // die Uhr muss sich noch ausweisen
    @Volatile private var pairing = false
    @Volatile private var waiting = false        // erst nach einem Tippen auf Koppeln weiter
    @Volatile private var failures = 0           // Verbindungen in Folge, bei denen sich die Uhr nicht ausweisen konnte

    fun connect(address: String) = handler.post {
        close()
        this.address = address
        waiting = false
        failures = 0
        open(false)
    }
    /** Koppelt neu, mit frischem Schlüssel. */
    fun pair(address: String) = handler.post {
        close()
        forget(address)
        this.address = address
        waiting = false
        failures = 0
        mayPair = true
        whenForgotten(address, 25) { if (gatt == null) open(false) }
    }
    /** Löscht Schlüssel und Kopplung am Handy. */
    fun forget(address: String) {
        keys[address] = null
        val device = context.getSystemService(BluetoothManager::class.java).adapter?.getRemoteDevice(address) ?: return
        // Es gibt keinen öffentlichen Weg; klappt es nicht, hilft der Hinweis in der App (Trust.FAILED)
        if (runCatching { device.bondState != BluetoothDevice.BOND_NONE }.getOrDefault(false))
            runCatching { BluetoothDevice::class.java.getMethod("removeBond").invoke(device) }.onFailure { Log.add("Bluetooth: Kopplung liess sich nicht löschen") }
    }
    private fun whenForgotten(address: String, tries: Int, then: () -> Unit) {
        val bonded = context.getSystemService(BluetoothManager::class.java).adapter?.getRemoteDevice(address)?.bondState == BluetoothDevice.BOND_BONDED
        if (bonded && tries > 0) handler.postDelayed({ if (this.address == address) whenForgotten(address, tries - 1, then) }, 200) else then()
    }
    /** Es eilt (Anruf): sofort suchen statt nebenbei. */
    fun hurry() = handler.post { if (address != null && session == null && !waiting) { close(); open(false) } }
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
        if (pairing) { pairing = false; waiting = true; events.onTrust(Trust.FAILED) }
        if (checking) { checking = false; if (++failures >= 3) events.onTrust(Trust.LOST) }
        if (ready) { ready = false; events.onLost() }
    }
    private fun again(delay: Long) {
        if (!waiting) handler.postDelayed({ if (gatt == null && !waiting) open(true) }, if (failures >= 3) 30_000 else delay)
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

    private suspend fun ask(lock: BluetoothGattCharacteristic, question: ByteArray): ByteArray? {
        if (!write(lock, question, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)) return null
        answer = null
        return if (run { it.readCharacteristic(lock) }) answer else null
    }
    /** false: Diese Verbindung nicht benutzen. */
    private suspend fun trusted(g: BluetoothGatt, a: String): Boolean {
        val lock = g.getService(OTA)?.getCharacteristic(LOCK)
        when (keys.next(a, lock != null)) {
            WatchKeys.Next.LEGACY -> { mayPair = false; events.onTrust(Trust.OLD); return true }
            WatchKeys.Next.REFUSE -> return suspicious(g, "Die Uhr ist plötzlich ungeschützt")
            WatchKeys.Next.PAIR -> {
                if (!mayPair) return stopFor(g, Trust.PAIR)
                mayPair = false
                if (!bond(g, a, lock!!)) return stopFor(g, Trust.FAILED)
            }
            WatchKeys.Next.CHECK -> {}
        }
        val nonce = ByteArray(WatchKeys.SIZE).also(SecureRandom()::nextBytes)
        val reply = ask(lock!!, WatchKeys.question(nonce))
        if (reply == null) { retry(g, "Die Uhr weist sich nicht aus"); return false }      // zählt in close()
        checking = false
        if (!WatchKeys.genuine(keys[a] ?: return false, nonce, reply)) return suspicious(g, "Falsche Antwort, das ist nicht die gekoppelte Uhr")
        failures = 0
        events.onTrust(Trust.OK)
        return true
    }
    private suspend fun bond(g: BluetoothGatt, a: String, lock: BluetoothGattCharacteristic): Boolean {
        val device = g.device
        // Nur eine frische Kopplung mit Code zählt
        if (device.bondState == BluetoothDevice.BOND_BONDED) { Log.add("Bluetooth: alte Kopplung ist noch da"); return false }
        pairing = true
        events.onTrust(Trust.CODE)
        Log.add("Bluetooth: koppeln")
        if (device.bondState == BluetoothDevice.BOND_NONE && !device.createBond()) return false
        val done = withTimeoutOrNull(70_000) {
            var started = false
            while (true) {
                val state = device.bondState
                if (state == BluetoothDevice.BOND_BONDED) return@withTimeoutOrNull true
                if (state == BluetoothDevice.BOND_BONDING) started = true else if (started) return@withTimeoutOrNull false
                delay(200)
            }
            @Suppress("UNREACHABLE_CODE") false
        }
        if (done != true) return false
        for (i in 1..3) {
            val secret = ask(lock, WatchKeys.FETCH)
            if (secret?.size == WatchKeys.SIZE) { keys[a] = secret; pairing = false; Log.add("Bluetooth: gekoppelt"); return true }
            delay(500)
        }
        return false
    }
    /** Wartet auf den Nutzer, statt sich dauernd neu zu verbinden. */
    private fun stopFor(g: BluetoothGatt, why: Trust): Boolean {
        handler.post {
            if (g !== gatt) return@post
            Log.add("Bluetooth: " + if (why == Trust.PAIR) "Uhr ist noch nicht gekoppelt" else "Koppeln fehlgeschlagen")
            waiting = true
            pairing = false
            close()
            events.onTrust(why)
        }
        return false
    }
    private fun suspicious(g: BluetoothGatt, why: String): Boolean {
        handler.post { if (g === gatt) { failures = 3; events.onTrust(Trust.LOST) } }
        retry(g, why)
        return false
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
        if (!trusted(g, g.device.address)) return                // vorher geht nichts hinaus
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
            again(2000)
        }
    }

    private val bulk = Mutex()                   // Firmware und Bilder benutzen denselben Weg
    private class Bulk(val answers: Channel<String>, val command: suspend (String) -> Unit, val push: suspend (ByteArray, (Float) -> Unit) -> Unit)
    private suspend fun <T> transfer(what: String, work: suspend Bulk.() -> T): T = bulk.withLock {
        val service = gatt?.getService(OTA) ?: error("Die Uhr ist nicht verbunden.")
        val ctrl = service.getCharacteristic(OTA_CTRL)
        val data = service.getCharacteristic(OTA_DATA)
        val answers = Channel<String>(Channel.UNLIMITED)
        control = { answers.trySend(it) }
        try {
            if (!listen(ctrl)) {
                Log.add("$what: Anmeldung abgelehnt, noch ein Versuch")
                delay(1000)
                if (!listen(ctrl)) error("Die Uhr nimmt das nicht an. $RETRY (1)")
            }
            Bulk(answers, { if (!write(ctrl, it.toByteArray(), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)) error(BROKEN) }) { bytes, progress ->
                fast(true)
                val chunk = minOf(mtu - 3, 244)
                var sent = 0
                while (sent < bytes.size) {
                    // Die Uhr bestätigt jeweils nach mindestens 4096 Bytes
                    val stop = minOf(sent + (4096 + chunk - 1) / chunk * chunk, bytes.size)
                    while (sent < stop) {
                        val end = minOf(sent + chunk, stop)
                        if (!write(data, bytes.copyOfRange(sent, end), BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)) error(BROKEN)
                        sent = end
                    }
                    val answer = withTimeoutOrNull(20_000) { answers.receive() } ?: error("Die Uhr antwortet nicht mehr.")
                    if (answer != "OK $sent") error(answer.removePrefix("ERR "))
                    progress(sent.toFloat() / bytes.size)
                }
            }.work()
        } finally {
            control = null
            fast(false)
        }
    }

    /** Überträgt eine geprüfte Firmware. Gegenstück: ota.cpp */
    suspend fun update(image: ByteArray, waiting: () -> Unit, progress: (Float) -> Unit) = transfer("Update") {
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
        push(image, progress)
        command("END")
        val answer = withTimeoutOrNull(30_000) { answers.receive() } ?: error("Die Uhr hat das Ende nicht bestätigt.")
        if (answer != "DONE") error(answer.removePrefix("ERR "))
    }

    /** Bringt ein Hintergrundbild auf die Uhr; hat sie es schon, ist es gleich fertig. Gegenstück: background.cpp */
    suspend fun picture(id: String, pixels: ByteArray, progress: (Float) -> Unit) = transfer("Bild") {
        command("IMG $id ${pixels.size}")
        val first = withTimeoutOrNull(15_000) { answers.receive() } ?: error("Die Uhr antwortet nicht. $RETRY (2)")
        if (first == "DONE") return@transfer
        if (first != "OK 0") error(first.removePrefix("ERR "))
        push(pixels, progress)
        command("END")
        val answer = withTimeoutOrNull(30_000) { answers.receive() } ?: error("Die Uhr hat das Bild nicht bestätigt.")
        if (answer != "DONE") error(answer.removePrefix("ERR "))
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, state: Int) {
            if (g !== gatt) return
            if (state == BluetoothProfile.STATE_CONNECTED) {
                Log.add("Bluetooth: verbunden")
                mtu = 23
                checking = keys[g.device.address] != null      // passt der Schlüssel nicht mehr, trennt Android oft vor der Prüfung
                session = scope.launch { setUp(g) }
            } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                Log.add("Bluetooth: getrennt ($status)")
                close()
                again(1000)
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
        override fun onCharacteristicRead(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray, status: Int) {
            if (g !== gatt) return
            answer = value
            pending?.complete(status == BluetoothGatt.GATT_SUCCESS)
        }
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (g !== gatt) return                    // kommt erst nach listen(), also nur von der echten Uhr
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
        private val LOCK = UUID.fromString("7a1e0006-5b0e-4c2a-9c3f-2f6b1d9e4a10")
        private val CONFIG = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
