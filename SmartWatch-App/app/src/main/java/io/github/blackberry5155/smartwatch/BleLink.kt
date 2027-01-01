package io.github.blackberry5155.smartwatch

import android.annotation.SuppressLint
import android.bluetooth.*
import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.os.PowerManager
import android.os.SystemClock
import kotlinx.coroutines.*
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.SecureRandom
import java.util.UUID
import java.util.concurrent.atomic.AtomicInteger

/**
 * Bluetooth-Verbindung zur Uhr. Verbindet sich nach jeder Trennung von selbst wieder.
 * onReady, onLine und onLost kommen alle vom selben Thread und darum immer in der richtigen Reihenfolge.
 */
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
    @Volatile private var pieces: ((ByteArray) -> Unit)? = null           // Teile einer Datei von der Uhr
    @Volatile var ready = false; private set
    @Volatile private var greeting: CompletableDeferred<Unit>? = null      // die Uhr hat sich gemeldet
    private var direct = false                   // sucht gerade mit voller Kraft statt nebenbei
    private var urgentUntil = 0L
    private var visible = false                  // App offen: nicht nebenbei suchen
    /** Schläft das Handy mitten im Verbinden ein, bleibt die Uhr verbunden, und die App weiss nichts davon. */
    private val power = context.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "SmartWatch:verbinden").apply { setReferenceCounted(false) }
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
    /** Es eilt (Anruf, App geöffnet): sofort suchen statt nebenbei. */
    fun hurry() = handler.post {
        if (address == null || ready || waiting || mayPair) return@post       // mayPair: die alte Kopplung wird noch gelöscht
        urgentUntil = SystemClock.elapsedRealtime() + 10_000        // legt sie sich gerade erst schlafen, gilt es für den nächsten Versuch
        if (session == null && !(direct && gatt != null)) { close(); open(false) }
    }
    /** Solange die App offen ist, sucht sie die Uhr immer mit voller Kraft. */
    fun visible(on: Boolean) { handler.post { visible = on }; if (on) hurry() }
    /** Die Uhr legt sich schlafen und trennt gleich. Was jetzt kommt, wartet bis zum nächsten Mal. */
    private fun rest(g: BluetoothGatt) {
        events.onLost()
        stayAwake(5_000)
        // Bleibt die Trennung aus, wäre die Uhr beim Aufwachen nicht zu sehen
        handler.postDelayed({ if (g === gatt) { Log.add("Bluetooth: Trennung fehlt"); close(); again(300) } }, 2000)
    }
    private fun lost() { if (ready) { ready = false; events.onLost() } }
    private fun stayAwake(ms: Long) { runCatching { power.acquire(ms) } }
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
        direct = !automatic
        gatt = adapter.getRemoteDevice(a).connectGatt(context, automatic, callback, BluetoothDevice.TRANSPORT_LE, BluetoothDevice.PHY_LE_1M_MASK, handler)
        if (gatt == null) again(10_000)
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
        lost()
    }
    private fun again(delay: Long) {
        if (!waiting) handler.postDelayed({ if (gatt == null && !waiting) open(!visible && SystemClock.elapsedRealtime() > urgentUntil) }, if (failures >= 3) 30_000 else delay)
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
    private suspend fun listen(c: BluetoothGattCharacteristic, on: Boolean = true): Boolean {
        val g = gatt ?: return false
        g.setCharacteristicNotification(c, true)
        val d = c.getDescriptor(CONFIG) ?: return false
        return run { it.writeDescriptor(d, if (on) BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE else BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS }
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
        fast(true)                               // Dienste lesen braucht viele kleine Pakete
        delay(150)
        run { it.requestMtu(247) }
        if (!run(20_000) { it.discoverServices() }) return retry(g, "Dienste nicht gefunden")
        val uart = g.getService(UART)
        val rx = uart?.getCharacteristic(RX)
        val tx = uart?.getCharacteristic(TX)
        if (rx == null || tx == null) return retry(g, "keine SmartWatch")
        if (!trusted(g, g.device.address)) return                // vorher geht nichts hinaus
        uart.getCharacteristic(VOICE)?.let { listen(it) }        // fehlt bei alter Firmware
        while (outgoing.tryReceive().isSuccess) Unit             // Reste der letzten Verbindung
        val greeted = CompletableDeferred<Unit>()
        greeting = greeted
        // Zuerst melden, dann zuhören: Sonst kämen die ersten Zeilen der Uhr vor der Verbindung an
        val opened = CompletableDeferred<Boolean>()
        handler.post { if (g === gatt) { ready = true; events.onReady(); opened.complete(true) } else opened.complete(false) }
        if (!opened.await()) return
        if (!listen(tx)) return retry(g, "Uhr antwortet nicht")      // danach begrüsst uns die Uhr
        scope.launch(currentCoroutineContext()[Job]!!) { insist(g, tx, greeted) }
        for (first in outgoing) {
            val text = StringBuilder(first)
            while (text.length < 2000) text.append(outgoing.tryReceive().getOrNull() ?: break)
            val bytes = text.toString().toByteArray(Charsets.US_ASCII)
            val size = mtu - 3
            for ((i, start) in (bytes.indices step size).withIndex()) {
                val end = minOf(start + size, bytes.size)
                // Jedes vierte Paket und das letzte bestätigt die Uhr, das bremst, wenn sie nicht nachkommt
                val type = if (i % 4 == 3 || end == bytes.size) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                if (!write(rx, bytes.copyOfRange(start, end), type)) return retry(g, "Schreiben fehlgeschlagen")
            }
        }
    }
    /**
     * Ohne Begrüssung weiss die App nicht, ob die Uhr wach ist. Sie bleibt aus, wenn die Uhr von einer kurzen Unterbrechung
     * nichts gemerkt hat: Dann sind wir für sie immer noch angemeldet. Also ab- und wieder anmelden, sonst neu verbinden.
     */
    private suspend fun insist(g: BluetoothGatt, tx: BluetoothGattCharacteristic, greeted: CompletableDeferred<Unit>) {
        if (withTimeoutOrNull(3000) { greeted.await() } == null) {
            Log.add("Bluetooth: Begrüssung fehlt")
            listen(tx, false)
            if (!listen(tx) || withTimeoutOrNull(8000) { greeted.await() } == null) return retry(g, "Uhr begrüsst nicht")
        }
        delay(5000)                              // den ersten Abgleich noch rasch erledigen
        if (control == null) fast(false)
    }
    private fun retry(g: BluetoothGatt, why: String) {
        handler.post {
            if (g !== gatt) return@post           // schon getrennt, der nächste Versuch läuft
            Log.add("Bluetooth: $why")
            close()
            again(2000)
        }
    }

    private val bulk = Mutex()                   // Firmware, Bilder und Dateien benutzen denselben Weg
    private val urgent = AtomicInteger()         // so viele warten, bis eine Datei von der Uhr Platz macht
    private class Bulk(val answers: Channel<String>, val command: suspend (String) -> Unit, val push: suspend (ByteArray, (Float) -> Unit) -> Unit)
    private suspend fun <T> transfer(what: String, patient: Boolean = false, work: suspend Bulk.() -> T): T {
        if (patient) bulk.lock()
        else { urgent.incrementAndGet(); try { bulk.lock() } finally { urgent.decrementAndGet() } }
        try { return exchange(what, work) } finally { bulk.unlock() }
    }
    private suspend fun <T> exchange(what: String, work: suspend Bulk.() -> T): T {
        val service = gatt?.getService(OTA) ?: error("Die Uhr ist nicht verbunden.")
        val ctrl = service.getCharacteristic(OTA_CTRL)
        val data = service.getCharacteristic(OTA_DATA)
        val answers = Channel<String>(Channel.UNLIMITED)
        control = { answers.trySend(it) }
        // Ein angefangenes Schreiben immer abwarten, auch beim Abbrechen: Sonst stolpert der nächste Auftrag darüber
        suspend fun put(c: BluetoothGattCharacteristic, bytes: ByteArray, type: Int) { if (!withContext(NonCancellable) { write(c, bytes, type) }) error(BROKEN) }
        try {
            if (!listen(ctrl)) {
                Log.add("$what: Anmeldung abgelehnt, noch ein Versuch")
                delay(1000)
                if (!listen(ctrl)) error("Die Uhr nimmt das nicht an. $RETRY (1)")
            }
            return Bulk(answers, { put(ctrl, it.toByteArray(), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) }) { bytes, progress ->
                fast(true)
                val chunk = minOf(mtu - 3, 244)
                var sent = 0
                while (sent < bytes.size) {
                    // Die Uhr bestätigt jeweils nach mindestens 4096 Bytes
                    val stop = minOf(sent + (4096 + chunk - 1) / chunk * chunk, bytes.size)
                    while (sent < stop) {
                        val end = minOf(sent + chunk, stop)
                        put(data, bytes.copyOfRange(sent, end), BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
                        sent = end
                    }
                    val answer = withTimeoutOrNull(20_000) { answers.receive() } ?: error("Die Uhr antwortet nicht mehr.")
                    if (answer != "OK $sent") error(answer.removePrefix("ERR "))
                    progress(sent.toFloat() / bytes.size)
                }
            }.work()
        } finally {
            control = null
            pieces = null
            fast(false)
        }
    }

    /** Bricht an der Uhr ab, wenn [work] nicht bis ans Ende kommt. */
    private suspend fun <T> Bulk.orStop(work: suspend () -> T): T = try { work() } catch (e: Throwable) {
        withContext(NonCancellable) { runCatching { command("STOP") } }
        throw e
    }
    /**
     * Holt Daten von der Uhr, Gegenstück: transfer.cpp. [store] bekommt jedes Stück mit seiner Stelle.
     * false: Etwas anderes hat Vorrang, danach ab der erreichten Stelle weitermachen.
     */
    private suspend fun Bulk.fetch(from: Long, whole: Boolean, request: (Long) -> String, store: (Long, ByteArray) -> Unit, progress: (Long, Long) -> Unit): Boolean = orStop {
        val stream = Channel<Any>(Channel.UNLIMITED)     // Antworten und Daten in der Reihenfolge, in der sie kommen
        pieces = { stream.trySend(it) }
        control = { stream.trySend(it) }
        fast(true)
        var at = from
        var total = -1L                          // -1: Die Uhr hat noch nicht zugesagt. Was vorher kommt, gehört zum letzten Auftrag
        var told = from
        var tries = 0
        suspend fun ask() { if (whole) at = 0; total = -1; told = at; command(request(at)) }
        ask()
        while (true) {
            val next = withTimeoutOrNull(8_000) { stream.receive() }
            when {
                next is String && next.startsWith("SIZE ") -> { total = next.drop(5).toLong(); if (at > total) error("Die Datei hat sich geändert.") }
                next is String && next.startsWith("ERR ") -> error(next.drop(4).trimEnd('.') + ".")
                next is ByteArray && total >= 0 -> {
                    val place = ByteBuffer.wrap(next).order(ByteOrder.LITTLE_ENDIAN).int.toLong() and 0x7FFFFFFF
                    if (place == at) { store(at, next.copyOfRange(4, next.size)); at += next.size - 4; tries = 0 }
                    else if (place > at) { if (++tries > 4) error("Die Übertragung ist gestört."); ask() }
                }
                next == null -> { if (++tries > 2) error("Die Uhr antwortet nicht mehr."); ask() }
            }
            if (total < 0) continue
            if (at >= total) { command("ACK $total"); progress(total, total); return@orStop true }
            if (at - told >= 16_384) {
                command("ACK $at")
                told = at
                progress(at, total)
                if (!whole && urgent.get() > 0) { command("STOP"); return@orStop false }
            }
        }
        @Suppress("UNREACHABLE_CODE") true
    }
    private suspend fun Bulk.expect(wanted: String, seconds: Int) {
        val answer = withTimeoutOrNull(seconds * 1000L) { answers.receive() } ?: error("Die Uhr antwortet nicht.")
        if (answer != wanted) error(answer.removePrefix("ERR ").trimEnd('.') + ".")
    }
    suspend fun list(folder: String): String = transfer("Ordner") {
        val all = ByteArrayOutputStream()
        fetch(0, true, { "LIST $folder" }, { at, piece -> if (at == 0L) all.reset(); all.write(piece) }) { _, _ -> }
        all.toString("UTF-8")
    }
    suspend fun get(path: String, from: Long, store: (ByteArray) -> Unit, progress: (Long, Long) -> Unit): Boolean =
        transfer("Datei", true) { fetch(from, false, { "GET $it $path" }, { _, piece -> store(piece) }, progress) }
    suspend fun put(path: String, bytes: ByteArray, progress: (Float) -> Unit) = transfer("Datei") {
        orStop {
            command("PUT ${bytes.size} $path")
            expect("OK 0", 15)
            push(bytes, progress)
            command("END")
            expect("DONE", 30)
        }
    }
    suspend fun delete(path: String) = transfer("Löschen") { command("DEL $path"); expect("DONE", 15) }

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

    /** Ein Foto aus einer Nachricht, das an der Uhr gerade offen ist. Gegenstück: photo.cpp */
    suspend fun photo(id: Long, jpeg: ByteArray) = transfer("Foto") {
        orStop {
            command("PIC $id ${jpeg.size}")
            expect("OK 0", 15)
            push(jpeg) {}
            command("END")
            expect("DONE", 15)
        }
    }

    /** Kartenbilder, um die die Uhr gebeten hat, alle in einem Auftrag. Gegenstück: photo.cpp */
    suspend fun tiles(some: List<Pair<MapTile, ByteArray>>) = transfer("Karte") {
        orStop {
            for ((t, png) in some) {
                command("MAP ${t.z} ${t.x} ${t.y} ${png.size}")
                expect("OK 0", 15)
                push(png) {}
                command("END")
                expect("DONE", 15)
            }
        }
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, state: Int) {
            if (g !== gatt) return
            if (state == BluetoothProfile.STATE_CONNECTED) {
                Log.add("Bluetooth: verbunden")
                stayAwake(20_000)                // bis die Uhr begrüsst hat
                mtu = 23
                checking = keys[g.device.address] != null      // passt der Schlüssel nicht mehr, trennt Android oft vor der Prüfung
                session = scope.launch { setUp(g) }
            } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                Log.add("Bluetooth: getrennt ($status)")
                stayAwake(5_000)
                close()
                again(if (status == 0) 300 else 1000)      // gescheitert: nicht hetzen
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
                // Ton und Dateien teilen sich den Weg; bei Dateien ist das oberste Bit der Stelle gesetzt
                VOICE -> if (value.size > 4 && value[3] < 0) pieces?.invoke(value) else events.onVoice(value)
                OTA_CTRL -> control?.invoke(String(value))
                TX -> for (b in value) {
                    if (b != '\n'.code.toByte()) { if (received.size() < 20_000) received.write(b.toInt()); continue }
                    val line = received.toString("UTF-8").trim()
                    received.reset()
                    if (line.isNotEmpty()) take(g, line)
                }
            }
        }
    }

    private fun take(g: BluetoothGatt, line: String) {
        if (!ready) return                       // sie hat sich schon abgemeldet
        val type = TYPE.find(line)?.groupValues?.get(1)
        if (type == "nap") ready = false         // ab jetzt geht nichts mehr hinaus
        events.onLine(line)
        if (type == "ver") { greeting?.complete(Unit); stayAwake(5_000) }
        if (type == "nap") rest(g)
    }

    companion object {
        private val TYPE = Regex("^\\{\"t\":\"(\\w+)\"")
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
