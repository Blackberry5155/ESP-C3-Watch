package io.github.blackberry5155.smartwatch

import android.app.Application
import android.content.Context
import android.content.SharedPreferences
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.widget.Toast
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import org.json.JSONObject
import java.io.File
import java.time.LocalTime
import java.time.format.DateTimeFormatter

class App : Application() {
    override fun onCreate() {
        super.onCreate()
        Hub.start(this)
    }
}

/** Protokoll zur Fehlersuche. Nur Technik: keine Namen, keine Texte. Bleibt auf dem Handy, bis man es selbst teilt. */
object Log {
    private val time = DateTimeFormatter.ofPattern("HH:mm:ss")
    private val lines = ArrayDeque<String>()
    @Synchronized fun add(text: String) {
        android.util.Log.i("SmartWatch", text)
        lines.addLast(LocalTime.now().format(time) + " " + text)
        while (lines.size > 400) lines.removeFirst()
    }
    @Synchronized fun text() = lines.joinToString("\n")
}

data class WatchState(
    val address: String? = null, val connected: Boolean = false, val battery: Int = -1, val firmware: String? = null,
    val steps: Map<String, Int> = emptyMap(), val finding: Boolean = false, val asleep: Boolean = false,
    val trust: Trust = Trust.OK, val nap: Int = 5, val charges: List<Charge> = emptyList()
) {
    val awake get() = connected && !asleep
}

/** Verbindet die Uhr mit allem, was das Handy kann. Läuft auf dem Haupt-Thread. */
object Hub : BleLink.Events {
    lateinit var context: Context; private set
    lateinit var settings: SharedPreferences; private set
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    val watch = MutableStateFlow(WatchState())

    lateinit var ble: BleLink; private set
    lateinit var contacts: Contacts; private set
    lateinit var calls: Calls; private set
    lateinit var music: Music; private set
    lateinit var gps: Gps; private set
    lateinit var finder: Finder; private set
    lateinit var outbox: Outbox; private set
    lateinit var messages: Messages; private set
    lateinit var photos: Photos; private set
    lateinit var speech: SpeechPack; private set
    lateinit var assistant: Assistant; private set
    lateinit var pictures: Pictures; private set
    lateinit var custom: Customizer; private set
    lateinit var lock: WatchLock; private set
    lateinit var apps: WatchApps; private set
    lateinit var backup: Backup; private set
    lateinit var player: Player; private set
    lateinit var files: WatchFiles; private set
    lateinit var navigator: Navigator; private set
    private lateinit var tiles: Tiles
    private lateinit var battery: BatteryLog
    private lateinit var beacon: Beacon
    private var timer: Job? = null
    private var resting: Job? = null
    private var greeted: Job? = null              // was nach der Begrüssung läuft, endet mit der Verbindung
    private var contactsAt = 0L
    private const val VISIT = 60_000L

    fun start(app: Application) {
        context = app
        settings = app.getSharedPreferences("app", Context.MODE_PRIVATE)
        ble = BleLink(app, CoroutineScope(SupervisorJob() + Dispatchers.Default), WatchKeys(settings), this)
        contacts = Contacts(app)
        calls = Calls(app, ble::send, ::ringing)
        beacon = Beacon(app)
        music = Music(app, ble::send)
        gps = Gps(app, ble::send)
        finder = Finder(app)
        speech = SpeechPack(scope) { SpeechPack.Android(app) }
        photos = Photos(app, scope, ble::send) { id, jpeg -> withContext(Dispatchers.Default) { ble.photo(id, jpeg) } }
        messages = Messages(app, settings, photos, ble::send)
        outbox = Outbox(app, settings, messages, contacts) { ble.ready && normal && ble.sendNow(it) }
        assistant = Assistant(app, scope, ble)
        pictures = Pictures(app)
        custom = Customizer(settings, scope, pictures, object : Customizer.Link {
            override val ready get() = ble.ready && normal
            override fun send(line: String) = ble.sendNow(line)
            override suspend fun picture(id: String, pixels: ByteArray, progress: (Float) -> Unit) = withContext(Dispatchers.Default) { ble.picture(id, pixels, progress) }
        })
        apps = WatchApps(settings)
        lock = WatchLock(settings) { ble.ready && normal && ble.sendNow(it) }
        player = Player(app)
        files = WatchFiles(app, scope, object : WatchFiles.Link {
            override val ready get() = ble.ready && normal
            override suspend fun list(folder: String) = withContext(Dispatchers.Default) { ble.list(folder) }
            override suspend fun get(path: String, from: Long, store: (ByteArray) -> Unit, progress: (Long, Long) -> Unit) = ble.get(path, from, store, progress)
            override suspend fun put(path: String, bytes: ByteArray, progress: (Float) -> Unit) = withContext(Dispatchers.Default) { ble.put(path, bytes, progress) }
            override suspend fun delete(path: String) = withContext(Dispatchers.Default) { ble.delete(path) }
            override fun tell(text: String) = ble.send(Protocol.line("file", "msg" to text))
        }, player)
        navigator = Navigator(settings, scope, StreetStore(File(app.filesDir, "strassen")), Navigator.Android(app, gps)) { if (ble.ready && normal) ble.send(it) }
        tiles = Tiles(File(app.cacheDir, "karte"), scope, Tiles::fromWeb, { some -> withContext(Dispatchers.Default) { ble.tiles(some) } }) { ble.send(Protocol.line("tile", "msg" to it)) }
        battery = BatteryLog(File(app.filesDir, "akku.txt"))
        backup = Backup(settings, pictures, custom, battery)
        watch.value = WatchState(settings.getString("address", null), steps = loadSteps(), charges = battery.all)
    }

    /** false während der kurzen Kontrolle im Schlafmodus: Dann will die Uhr nur Mitteilungen. */
    var normal = false; private set

    /** Eine schlafende Uhr hört nur auf die Kennung. */
    private fun ringing(on: Boolean) {
        val address = watch.value.address
        if (!on || address == null) return beacon.stop()
        if (ble.ready || beacon.sending) return
        beacon.start(address)
        ble.hurry()
    }

    /** Eine andere Uhr wählen, null: keine. */
    fun pair(address: String?) {
        watch.value.address?.let(ble::forget)
        settings.edit().putString("address", address).apply()
        custom.forget()
        lock.forget()
        apps.forget()
        watch.value = WatchState(address, steps = watch.value.steps, charges = watch.value.charges, trust = if (address == null) Trust.OK else Trust.CODE)
        if (address == null) ble.disconnect() else { WatchService.start(context); ble.pair(address) }
    }
    /** Dieselbe Uhr neu koppeln. */
    fun pairAgain() {
        val address = watch.value.address ?: return
        watch.value = watch.value.copy(trust = Trust.CODE)
        WatchService.start(context)
        ble.pair(address)
    }

    fun toast(text: String) = Handler(Looper.getMainLooper()).post { Toast.makeText(context, text, Toast.LENGTH_SHORT).show() }

    override fun onReady() { scope.launch { beacon.stop(); watch.value = watch.value.copy(connected = true) } }
    override fun onLost() {
        scope.launch {
            normal = false
            lock.lostConnection()
            greeted?.cancel()
            timer?.cancel()
            gps.power(false)
            finder.ring(false)
            assistant.stop()
            tiles.stop()
            watch.value = watch.value.copy(connected = false, finding = false)
        }
    }
    override fun onTrust(trust: Trust) { scope.launch { watch.value = watch.value.copy(trust = trust) } }
    override fun onVoice(packet: ByteArray) { scope.launch { assistant.packet(packet) } }
    override fun onLine(line: String) {
        val json = runCatching { JSONObject(line) }.getOrNull() ?: return Log.add("Uhr: unlesbare Zeile")
        scope.launch { runCatching { handle(json) }.onFailure { Log.add("Uhr: ${json.optString("t")}: ${it.javaClass.simpleName}") } }
    }

    private suspend fun handle(j: JSONObject) {
        val type = j.optString("t")
        val action = j.optString("n")
        when (type) {
            "nap" -> {
                Log.add("Uhr: schläft")
                watch.value = watch.value.copy(nap = j.optInt("m", 5).coerceIn(1, 120))
                sleeps(true)                     // danach meldet BleLink die Trennung
                if (calls.ringing) ringing(true)
            }
            "ver" -> greet(j.optString("app").ifEmpty { null }, j.optBoolean("sleep"))
            "log" -> Log.add("Uhr: ${j.optString("m").take(400)}")
            "status" -> if (j.has("bat")) watch.value = watch.value.copy(battery = j.getInt("bat"))
            "notify" -> if (action == "REPLY") messages.reply(j.getLong("id"), j.getString("msg")) else messages.dismiss(j.getLong("id"))
            "photo" -> photos.show(j.getLong("id"), j.optBoolean("big"))
            "send" -> outbox.add(j.getLong("id"), j.getString("app"), j.getString("name"), j.getString("msg"))
            "config" -> custom.report(j)
            "apps" -> apps.report(j)
            "contacts" -> contacts.lines().forEach(ble::send)
            "call" -> calls.act(action)
            "music" -> music.act(action)
            "findPhone" -> finder.ring(j.optBoolean("n"))
            "gps_power" -> gps.power(j.optBoolean("status"))
            "steps" -> saveSteps(StepHistory.parse("${j.getInt("d")}:${j.getInt("n")}"))
            "stepDays" -> saveSteps(StepHistory.parse(j.getString("v")))
            "battery" -> {
                val saved = withContext(Dispatchers.IO) { battery.add(j.getString("v")) }
                watch.value = watch.value.copy(charges = battery.all)
                saved?.let { ble.send(Protocol.line("batteryAck", "at" to it)) }
            }
            "lock" -> lock.report(j)
            "file" -> files.fromWatch(j.getString("do"), WatchFile(j.getString("p"), false, j.optLong("size", -1), j.optLong("time", -1)))
            "voice" -> assistant.voice(j.getLong("id"), j.getString("k") == "ask", j.optBoolean("new"), j.getInt("n"))
            "ask" -> assistant.ask(j.getLong("id"), j.getString("msg"), j.optBoolean("new"))
            "camera" -> {
                val control = ScreenControl.current
                val result = if (control == null) "Schalte in der Handy-App die Bedienungshilfe ein." else if (action == "OPEN") control.openCamera() else control.shoot()
                ble.send(Protocol.line("camera", "msg" to result))
            }
            "tile" -> tiles.ask(j.getString("l"))
            "dest" -> navigator.fromWatch(j)
            "cancel" -> assistant.cancel(j.getLong("id"))
        }
    }

    private fun sleeps(on: Boolean) {
        watch.value = watch.value.copy(asleep = on)
        resting?.cancel()
        // Zwei Kontrollen verpasst: Die Uhr ist wohl nicht mehr in der Nähe
        if (on) resting = scope.launch { delay((2L * watch.value.nap + 2) * 60_000); watch.value = watch.value.copy(asleep = false) }
    }
    private fun greet(firmware: String?, sleeping: Boolean) {
        Log.add("Uhr: Firmware ${firmware ?: "alt"}${if (sleeping) ", kurze Kontrolle" else ""}")
        ble.send("setTime(${System.currentTimeMillis() / 1000})\n")
        watch.value = watch.value.copy(firmware = firmware ?: "")
        apps.firmware(firmware ?: "")
        sleeps(sleeping)
        calls.report()
        messages.flush()
        greeted?.cancel()
        if (sleeping) {
            // Eine Kontrolle dauert höchstens 45 Sekunden. Ist die Uhr dann noch da, ist sie wach
            greeted = scope.launch { delay(VISIT); Log.add("Uhr: ist doch wach"); greet(firmware, false) }
            return
        }
        normal = true
        greeted = scope.launch { sync() }
    }
    private suspend fun sync() {
        // Alle Kontakte zu lesen dauert; die Uhr verbindet sich oft
        if (contacts.all.isEmpty() || SystemClock.elapsedRealtime() - contactsAt > 15 * 60_000) loadContacts()
        hello()
        ble.send(Protocol.line("is_gps_active"))
        music.report(true)
        if (navigator.running) navigator.report() else ble.send(messages.navigation ?: Navigation.NONE)
        outbox.report()
        timer?.cancel()
        timer = scope.launch {
            while (true) {
                ble.send(Agenda.load(context))
                Weather.load(context).forEach(ble::send)
                delay(60 * 60_000)
                refreshContacts()
                ble.send("setTime(${System.currentTimeMillis() / 1000})\n")
            }
        }
    }

    private suspend fun loadContacts() { withContext(Dispatchers.IO) { contacts.load() }; contactsAt = SystemClock.elapsedRealtime() }
    private fun hello() = ble.send(Protocol.line("hello", "contacts" to contacts.revision, "apps" to apps.mark, "nav" to 1, "map" to 1))
    /** Neue Kontakte oder gerade erteilte Berechtigung: Die Uhr holt die Liste, wenn sich etwas geändert hat. */
    suspend fun refreshContacts() {
        val before = contacts.revision
        loadContacts()
        if (normal && contacts.revision != before) hello()
    }

    /** Gerade erteilte Freigaben gleich benutzen. */
    suspend fun permitted() { refreshContacts(); if (normal) ble.send(Agenda.load(context)) }

    fun find(on: Boolean) {
        ble.send(Protocol.line("find", "n" to on))
        watch.value = watch.value.copy(finding = on)
    }

    suspend fun restore(content: Backup.Content) {
        backup.apply(content, ::saveSteps)
        navigator.reload()
        watch.value = watch.value.copy(charges = battery.all)
    }

    private fun loadSteps(): Map<String, Int> {
        val j = JSONObject(settings.getString("steps", "{}")!!)
        return j.keys().asSequence().associateWith { j.getInt(it) }
    }
    private fun saveSteps(new: Map<String, Int>) {
        if (new.isEmpty()) return
        val all = StepHistory.merge(watch.value.steps, new)
        settings.edit().putString("steps", JSONObject(all).toString()).apply()
        watch.value = watch.value.copy(steps = all)
    }
}
