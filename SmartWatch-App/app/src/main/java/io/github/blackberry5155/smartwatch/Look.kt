package io.github.blackberry5155.smartwatch

import android.content.SharedPreferences
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import org.json.JSONObject

/** Ein Wecker. [minutes] seit Mitternacht, [days]: Bit 0 = Montag bis Bit 6 = Sonntag, 0 = nur einmal. */
data class WakeTime(val minutes: Int, val days: Int = 0, val on: Boolean = true)
data class Memo(val done: Boolean, val text: String)
/** Ein gespeicherter Timer der Uhr. */
data class Countdown(val seconds: Int, val name: String)

/** Alles, was sich an der Uhr einstellen lässt. Namen und Grenzen wie in settings.cpp der Firmware. */
data class Look(
    val face: Int = SPORT, val hands: Int = 0x3BD12F, val rings: Int = 0x3BD12F, val text: Int = 0x22E6E0, val bg: String = "", val dim: Int = 30,
    val seconds: Boolean = true, val digital: Boolean = true, val steps: Boolean = true, val weather: Boolean = true, val battery: Boolean = true,
    val messages: Boolean = true, val date: Boolean = true,
    val brightness: Int = 80, val timeout: Int = 30, val goal: Int = 10000, val hour24: Boolean = true, val mph: Boolean = false,
    val saver: Boolean = false, val wifi: Boolean = true, val popup: Boolean = true, val vibration: Boolean = true,
    val replies: List<String> = listOf("Ja", "Nein", "OK", "Danke!", "Bin unterwegs", "Melde mich später"),
    val apps: List<String> = WatchApp.FIRST, val alarms: List<WakeTime> = emptyList(), val notes: List<Memo> = emptyList(),
    val timers: List<Countdown> = listOf(Countdown(540, "Pasta"), Countdown(2700, "Wäsche")), val faces: List<FaceLayout> = emptyList(), val custom: Int = 0,
    val quiet: Boolean = false, val quietFrom: Int = 22 * 60, val quietTo: Int = 7 * 60, val lockWake: Boolean = false,
    val mapLook: Int = 0, val mapTurn: Boolean = true
) {
    /** null: eines der drei fest gezeichneten Zifferblätter. */
    val layout: FaceLayout? get() = if (face == CUSTOM) faces.getOrNull(custom) else FaceLayout.BUILT_IN.getOrNull(face - AGENDA)
    fun faceName() = layout?.name ?: NAMES.getOrElse(face) { NAMES[SPORT] }
    /** Werte aus einer Datei auf das begrenzen, was die Uhr annimmt. */
    fun clean(): Look {
        val ids = apps.filter(WatchApp::valid).distinct().take(100)              // unbekannte lässt die Uhr weg
        return copy(dim = dim.coerceIn(0, 80), brightness = brightness.coerceIn(10, 100), timeout = timeout.coerceIn(10, 120), goal = goal.coerceIn(1000, 30000),
            replies = replies.map { Protocol.watchName(it).take(MAX_REPLY) }.filter(String::isNotEmpty).distinct().take(MAX_REPLIES),
            apps = ids + WatchApp.BUILT_IN.filter { it.fixed && it.id !in ids }.map { it.id }, alarms = alarms.take(MAX_ALARMS),
            notes = notes.map { Memo(it.done, noteText(it.text)) }.filter { it.text.isNotEmpty() }.let { all -> (minOf(all.size, MAX_NOTES) downTo 0).first { fits(all.take(it)) }.let(all::take) },
            timers = timers.map { it.copy(name = timerName(it.name)) }.take(MAX_TIMERS), faces = faces.take(MAX_FACES))
    }
    /** Speichert ein eigenes Zifferblatt ([at] = null: neu) und zeigt es an. */
    fun keep(at: Int?, one: FaceLayout): Look {
        val all = if (at != null && at in faces.indices) faces.toMutableList().also { it[at] = one } else if (faces.size < MAX_FACES) faces + one else return this
        return copy(faces = all, custom = at?.takeIf { it in faces.indices } ?: all.lastIndex, face = CUSTOM)
    }
    fun drop(at: Int): Look = if (at !in faces.indices) this else copy(
        faces = faces.filterIndexed { i, _ -> i != at }, face = if (face == CUSTOM && custom == at) DIGITAL else face,
        custom = if (custom > at) custom - 1 else if (custom == at) 0 else custom)


    fun fields(): Map<String, Any> = mapOf(
        "face" to face, "hands" to hex(hands), "rings" to hex(rings), "text" to hex(text), "bg" to bg, "dim" to dim,
        "seconds" to seconds, "digital" to digital, "steps" to steps, "weather" to weather, "battery" to battery, "messages" to messages, "date" to date,
        "brightness" to brightness, "timeout" to timeout, "goal" to goal, "hour24" to hour24, "mph" to mph,
        "saver" to saver, "wifi" to wifi, "popup" to popup, "vibration" to vibration, "replies" to replies.joinToString("\n"),
        "apps" to apps.joinToString("\n"), "alarms" to alarms.joinToString("\n") { "${it.minutes}:${it.days}:${if (it.on) 1 else 0}" }, "notes" to joined(notes),
        "timers" to timers.joinToString("\n") { "${it.seconds}:${it.name}" }, "faces" to faces.joinToString("\n") { it.text() }, "custom" to custom,
        "quiet" to quiet, "quietFrom" to quietFrom, "quietTo" to quietTo, "lockWake" to lockWake, "mapLook" to mapLook, "mapTurn" to mapTurn
    )

    companion object {
        const val SPORT = 0; const val DIGITAL = 1; const val SIMPLE = 2; const val AGENDA = 3; const val CUSTOM = 6
        val NAMES = listOf("Sport", "Digital", "Schlicht")
        /** Ab dieser Firmware: Timer mit Namen, eigene Zifferblätter, Ruhezeit und Sperre. */
        const val FIRMWARE = "2.6.0"
        /** Ab dieser Firmware lässt sich die Karte einstellen. */
        const val MAP_FIRMWARE = "2.21.0"
        const val MAX_TIMERS = 8
        const val MAX_FACES = 6
        const val MAX_REPLIES = 8
        const val MAX_REPLY = 80
        const val MAX_ALARMS = 8
        const val MAX_NOTES = 20
        private const val MAX_NOTE = 159                     // Bytes, wie in settings.cpp
        private fun joined(notes: List<Memo>) = notes.joinToString("\n") { (if (it.done) "1" else "0") + it.text }
        const val MAX_TIMER = 40
        fun timerName(text: String) = Protocol.watchName(text).take(MAX_TIMER).trim().ifEmpty { "Timer" }
        /** So, wie die Uhr eine Notiz speichern und anzeigen kann. */
        fun noteText(text: String): String {
            var s = Protocol.watchName(text)
            while (s.toByteArray().size > MAX_NOTE) s = s.dropLast(1)
            return s.trim()
        }
        /** Alle Notizen gehen in einer Zeile zur Uhr. */
        fun fits(notes: List<Memo>) = notes.size <= MAX_NOTES && Protocol.quote(joined(notes)).length <= Protocol.MAX_LINE - 100
        private fun hex(c: Int) = "%06X".format(c and 0xFFFFFF)

        fun from(j: JSONObject): Look {
            val d = Look()
            fun color(name: String, other: Int) = j.optString(name).toIntOrNull(16) ?: other
            return Look(
                j.optInt("face", d.face).coerceIn(SPORT, CUSTOM), color("hands", d.hands), color("rings", d.rings), color("text", d.text), j.optString("bg"),
                j.optInt("dim", d.dim).coerceIn(0, 80), j.optBoolean("seconds", true), j.optBoolean("digital", true), j.optBoolean("steps", true),
                j.optBoolean("weather", true), j.optBoolean("battery", true), j.optBoolean("messages", true), j.optBoolean("date", true),
                j.optInt("brightness", d.brightness), j.optInt("timeout", d.timeout), j.optInt("goal", d.goal), j.optBoolean("hour24", true), j.optBoolean("mph"),
                j.optBoolean("saver"), j.optBoolean("wifi", true), j.optBoolean("popup", true), j.optBoolean("vibration", true),
                if (j.has("replies")) j.getString("replies").split('\n').filter(String::isNotEmpty) else d.replies,
                if (j.has("apps")) j.getString("apps").split('\n').filter(String::isNotEmpty) else d.apps,
                j.optString("alarms").split('\n').mapNotNull { line ->
                    val p = line.split(':').mapNotNull(String::toIntOrNull)
                    if (p.size == 3 && p[0] in 0 until 24 * 60 && p[1] in 0..127) WakeTime(p[0], p[1], p[2] != 0) else null
                },
                j.optString("notes").split('\n').filter { it.length > 1 }.map { Memo(it[0] == '1', it.drop(1)) },
                if (j.has("timers")) j.getString("timers").split('\n').mapNotNull { line ->
                    val seconds = line.substringBefore(':', "").toIntOrNull()
                    if (seconds != null && seconds in 1 until 24 * 3600) Countdown(seconds, line.substringAfter(':')) else null
                } else d.timers,
                j.optString("faces").split('\n').mapNotNull(FaceLayout::parse), j.optInt("custom").coerceIn(0, MAX_FACES - 1),
                j.optBoolean("quiet"), j.optInt("quietFrom", d.quietFrom).coerceIn(0, 1439), j.optInt("quietTo", d.quietTo).coerceIn(0, 1439), j.optBoolean("lockWake"),
                j.optInt("mapLook").coerceIn(0, 2), j.optBoolean("mapTurn", true)
            )
        }
    }
}

/**
 * Hält fest, was die Uhr zuletzt gemeldet hat und was am Handy seither umgestellt wurde.
 * Änderungen gehen sofort hinaus oder warten, bis die Uhr wieder wach ist. Läuft auf dem Haupt-Thread.
 */
class Customizer(private val store: SharedPreferences, private val scope: CoroutineScope, private val pictures: Pictures, private val link: Link) {
    interface Link {
        val ready: Boolean
        fun send(line: String): Boolean
        suspend fun picture(id: String, pixels: ByteArray, progress: (Float) -> Unit)
    }
    /** [look] ist null, solange die Uhr noch nie etwas gemeldet hat (oder ihre Firmware zu alt ist). */
    data class State(val look: Look? = null, val waiting: Boolean = false, val progress: Float? = null, val error: String? = null)

    private var reported = load("look")
    private var pending = load("lookPending") ?: JSONObject()
    private var job: Job? = null
    val state = MutableStateFlow(State())
    init { show() }

    private fun load(name: String) = store.getString(name, null)?.let { runCatching { JSONObject(it) }.getOrNull() }
    private fun show(progress: Float? = null, error: String? = state.value.error) {
        val all = reported?.let { JSONObject(it.toString()) }
        for (k in pending.keys()) all?.put(k, pending.get(k))
        state.value = State(all?.let(Look::from), pending.length() > 0, progress, error)
    }
    private fun save() = store.edit().putString("look", reported?.toString()).putString("lookPending", pending.toString()).apply()

    /** Die Uhr meldet ihren Stand: nach dem Verbinden und wenn man an der Uhr etwas umstellt. */
    fun report(j: JSONObject) {
        reported = JSONObject(j.toString()).apply { remove("t") }
        save(); show()
        link.send(Protocol.line("images", "keep" to pictures.all().joinToString(" ")))
        flush()
    }
    fun change(edit: (Look) -> Look) {
        val before = state.value.look ?: return
        val old = before.fields()
        for ((k, v) in edit(before).fields()) if (old[k] != v) pending.put(k, v)
        save(); show(state.value.progress, null)
        flush()
    }
    /** Alles aus einer Sicherung übernehmen, auch wenn diese Uhr noch nie verbunden war. */
    fun restore(look: Look) {
        if (state.value.look != null) return change { look }
        pending = JSONObject(look.fields())
        save(); show()
        flush()
    }
    fun forget() {
        job?.cancel()
        reported = null; pending = JSONObject()
        save(); show(error = null)
    }

    /** So viele Werte, wie in eine Zeile passen, mindestens einer. */
    private fun part(all: JSONObject): List<Pair<String, Any>> {
        val part = mutableListOf<Pair<String, Any>>()
        for (k in all.keys()) {
            part += k to all.get(k)
            if (part.size > 1 && Protocol.line("config", *part.toTypedArray()).length > Protocol.MAX_LINE) part.removeAt(part.lastIndex)
        }
        return part
    }
    private fun flush() {
        if (job?.isActive == true) return        // die laufende Runde nimmt Neues mit
        job = scope.launch {
            while (link.ready && pending.length() > 0) {
                val now = JSONObject(pending.toString())
                val bg = now.optString("bg")
                if (bg.isNotEmpty()) {
                    // Erst das Bild, dann der Rest: sonst wäre der Hintergrund kurz schwarz
                    try {
                        show(0f)
                        val pixels = withContext(Dispatchers.IO) { pictures.pixels(bg) }
                        link.picture(bg, pixels) { p -> scope.launch { if (state.value.progress != null) show(p) } }
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        Log.add("Bild: ${e.message}")
                        delay(300)                       // eine Trennung meldet sich über zwei Wege
                        if (!link.ready) break           // geht nach dem Verbinden weiter
                        if (pending.optString("bg") == bg) pending.remove("bg")
                        save(); show(error = e.message ?: "Das Bild liess sich nicht übertragen.")
                        continue
                    }
                    if (pending.optString("bg") != bg) continue           // inzwischen ein anderes gewählt
                }
                val part = part(now)
                if (!link.send(Protocol.line("config", *part.toTypedArray()))) break
                for ((k, _) in part) {
                    reported?.put(k, now.get(k))
                    if (pending.opt(k) == now.get(k)) pending.remove(k)
                }
                save(); show()
            }
            show()
        }
    }
}
