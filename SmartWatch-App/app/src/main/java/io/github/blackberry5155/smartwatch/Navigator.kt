package io.github.blackberry5155.smartwatch

import android.content.Context
import android.content.SharedPreferences
import android.location.Location
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.PowerManager
import android.os.SystemClock
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.time.LocalTime
import java.time.format.DateTimeFormatter

/** Eigene Navigation: sucht Ziele, rechnet die Route und führt. Die Uhr zeigt nur an. Ziele kommen nie ins Protokoll. */
class Navigator(private val settings: SharedPreferences, private val scope: CoroutineScope, private val store: StreetStore, private val phone: Phone, private val send: (String) -> Unit) {
    /** Was Android beisteuert; im Test ersetzt. */
    interface Phone {
        suspend fun here(): Pair<Double, Double>
        fun near(): Pair<Double, Double>?
        fun follow(use: ((lat: Double, lon: Double, accuracy: Double) -> Unit)?)
        fun say(text: String)
        fun search(text: String, near: Pair<Double, Double>?): List<Place> = Online.search(text, near)
        fun route(from: Pair<Double, Double>, to: Place, by: Travel): Route = Online.route(from, to, by)
        fun cell(c: Cell): Streets = Overpass.load(c)
        fun now(): Long = SystemClock.elapsedRealtime()
    }
    data class Run(val to: Place, val by: Travel, val distance: String, val text: String, val action: String, val eta: String)
    data class Loading(val done: Int, val all: Int, val note: String)
    /** [found]: Treffer der Suche, null = noch nicht gesucht. [region]: gespeicherte Felder und ihre Grösse. */
    data class State(
        val shown: Boolean = false, val found: List<Place>? = null, val chosen: Place? = null, val busy: String? = null, val error: String? = null,
        val saved: List<Place> = emptyList(), val recent: List<Place> = emptyList(), val run: Run? = null,
        val offline: Boolean = false, val speak: Boolean = true, val cells: Int = 0, val bytes: Long = 0, val loading: Loading? = null, val regionNote: String? = null
    )
    val state = MutableStateFlow(State())
    private var s get() = state.value; set(v) { state.value = v }

    private var job: Job? = null
    private var region: Job? = null
    private var again: Job? = null
    private var guide: Guide? = null
    private var ending: Job? = null
    private var sentAt = 0.0                      // so weit war die Fahrt beim letzten Senden der Linie
    private var routedAt = 0L
    private var line: String? = null
    private var offered = emptyList<Place>()      // die Liste, die an der Uhr steht
    private var offer = 0
    val running get() = s.run != null

    init { reload(); scope.launch { count() } }

    fun reload() { s = s.copy(saved = places(settings.getString(SAVED, null)), recent = places(settings.getString(RECENT, null)), offline = settings.getBoolean("nav:offline", false), speak = settings.getBoolean("nav:speak", true)) }
    private suspend fun count() { val (n, b) = withContext(Dispatchers.IO) { store.cells.size to store.bytes }; s = s.copy(cells = n, bytes = b) }

    fun open() { s = s.copy(shown = true, error = null) }
    fun back() {
        if (s.busy != null) cancel()
        s = if (s.chosen != null) s.copy(chosen = null, error = null) else if (s.found != null) s.copy(found = null, error = null) else s.copy(shown = false, error = null)
    }
    fun choose(p: Place) { s = s.copy(chosen = p, error = null) }
    fun setOffline(on: Boolean) { settings.edit().putBoolean("nav:offline", on).apply(); s = s.copy(offline = on) }
    fun setSpeak(on: Boolean) { settings.edit().putBoolean("nav:speak", on).apply(); s = s.copy(speak = on) }
    fun star(p: Place, on: Boolean) {
        val all = s.saved.filter { !it.same(p) }.let { if (on) listOf(p) + it else it }.take(30)
        keep(SAVED, all); s = s.copy(saved = all)
    }
    fun clearRecent() { keep(RECENT, emptyList()); s = s.copy(recent = emptyList()) }
    private fun keep(key: String, all: List<Place>) = settings.edit().putString(key, JSONArray(all.map { it.json() }).toString()).apply()

    fun cancel() { job?.cancel(); s = s.copy(busy = null) }
    /** Eine Arbeit nach der anderen; eine neue löst die alte ab. [fail] bekommt den Text für den Menschen. */
    private fun work(text: String, fail: (String) -> Unit, block: suspend () -> Unit) {
        job?.cancel()
        s = s.copy(busy = text, error = null)
        job = scope.launch {
            try { block(); s = s.copy(busy = null) }
            catch (e: CancellationException) { throw e }
            catch (e: Exception) {
                if (e !is Problem) Log.add("Navigation: ${e.javaClass.simpleName}")
                val why = (e as? Problem)?.message ?: "Das hat nicht geklappt."
                s = s.copy(busy = null, error = why); fail(why)
            }
        }
    }

    // ---------- Suchen ----------
    private suspend fun find(text: String): List<Place> {
        POINT.matchEntire(text.trim())?.let { m ->
            val a = m.groupValues[1].toDouble(); val b = m.groupValues[2].toDouble()
            if (a in -85.0..85.0 && b in -180.0..180.0) return listOf(Place("$a, $b", "Koordinaten", a, b))
        }
        val near = phone.near()
        val own = (s.saved + s.recent).filter { text.trim().lowercase() in it.name.lowercase() }
        suspend fun local() = withContext(Dispatchers.Default) { store.search(text, near) }
        val found = if (s.offline) local() else try { withContext(Dispatchers.IO) { phone.search(text.trim(), near) } } catch (e: Exception) {
            if (e !is IOException && e !is JSONException) throw e
            if (s.cells == 0 && own.isEmpty()) throw Problem("Die Suche braucht Internet oder eine gespeicherte Karte.")
            local()
        }
        return (own + found).fold(ArrayList()) { all, p -> if (all.none { it.same(p) && it.name == p.name }) all += p; all }
    }
    fun search(text: String) {
        if (text.isBlank()) return
        work("Suche läuft", {}) { s = s.copy(found = find(text), chosen = null) }
    }

    // ---------- Route ----------
    private suspend fun route(from: Pair<Double, Double>, to: Place, by: Travel): Route {
        suspend fun local() = withContext(Dispatchers.Default) { store.route(from, to, by) } ?: throw Problem("In den gespeicherten Strassen gibt es keine Verbindung dorthin.")
        if (s.offline) { if (s.cells == 0) throw Problem("Es ist noch keine Karte gespeichert. Lade zuerst eine Umgebung."); return local() }
        return try { withContext(Dispatchers.IO) { phone.route(from, to, by) } } catch (e: Exception) {
            if (e !is IOException && e !is JSONException) throw e
            Log.add("Navigation: Dienst nicht erreichbar")
            if (s.cells == 0) throw Problem("Der Routendienst ist nicht erreichbar. Ohne Internet geht es nur mit einer gespeicherten Karte.")
            local()
        }
    }
    fun go(to: Place, by: Travel, done: (String?) -> Unit = {}) = work("Route wird berechnet", { done(it) }) {
        val from = phone.here()
        val way = route(from, to, by)
        begin(to, by, way)
        s = s.copy(found = null, chosen = null, recent = (listOf(to) + s.recent.filter { !it.same(to) }).take(10))
        keep(RECENT, s.recent)
        done(null)
        phone.follow { lat, lon, accuracy -> moved(lat, lon, accuracy) }
    }
    private fun begin(to: Place, by: Travel, way: Route) {
        ending?.cancel(); again?.cancel()
        guide = Guide(way, by)
        routedAt = phone.now()
        line = null
        s = s.copy(run = Run(to, by, "", "", "", ""))
        draw()
        show(guide!!.step())
    }
    private fun draw() { val g = guide ?: return; sentAt = g.done; send(Protocol.line("route", "p" to g.line(), "to" to Protocol.watchName(s.run?.to?.name).take(80))) }

    private fun moved(lat: Double, lon: Double, accuracy: Double) {
        val g = guide ?: return
        val run = s.run ?: return
        if (accuracy > 100 || ending?.isActive == true) return
        val step = g.move(lat, lon, accuracy)
        if (step.arrived) return arrive(run)
        show(step)
        if (g.done - sentAt > Guide.AHEAD / 2) draw()
        // Die Dienste sind für gelegentliche Anfragen da, darum nicht öfter als alle 20 Sekunden
        if (step.lost && again?.isActive != true && phone.now() - routedAt >= PAUSE) {
            routedAt = phone.now()
            again = scope.launch {
                try { val way = route(lat to lon, run.to, run.by); again = null; begin(run.to, run.by, way) }
                catch (e: CancellationException) { throw e }
                catch (e: Exception) { Log.add("Navigation: keine neue Route, ${e.javaClass.simpleName}") }
            }
        }
    }
    private fun show(step: Guide.Step) {
        val run = s.run ?: return
        val eta = LocalTime.now().plusSeconds(step.seconds.toLong()).format(CLOCK) + ", noch " + Words.distance(step.left)
        val now = if (step.lost) run.copy(distance = "", text = "Neben der Route. Neue wird gesucht.", action = "", eta = eta)
        else run.copy(distance = Words.distance(step.toTurn), text = step.turn.text, action = step.turn.action, eta = eta)
        s = s.copy(run = now)
        if (step.say > 0 && s.speak) phone.say(if (step.say == 2) step.turn.text else "In ${Words.spoken(step.toTurn)}: ${step.turn.text}")
        tell(now, step.say > 0)
    }
    private fun tell(r: Run, buzz: Boolean) {
        // ohne „buzz“: derselbe Stand, damit gleiche Zeilen nicht doppelt zur Uhr gehen
        fun text(b: Boolean) = Protocol.line("nav", "instr" to Protocol.fit(Protocol.watchName(r.text), 400), "distance" to r.distance, "eta" to r.eta, "action" to r.action, "icon" to "", "buzz" to b)
        val plain = text(false)
        if (plain == line && !buzz) return
        line = plain
        send(text(buzz))
    }
    private fun arrive(run: Run) {
        phone.follow(null)
        again?.cancel()
        val now = run.copy(distance = "", text = "Ziel erreicht", action = "arrive", eta = run.to.name)
        s = s.copy(run = now)
        if (s.speak) phone.say("Du hast dein Ziel erreicht.")
        tell(now, true)
        ending = scope.launch { delay(20_000); stop() }
    }
    fun stop() {
        if (!running) return
        phone.follow(null)
        again?.cancel(); ending?.cancel()
        guide = null; line = null
        s = s.copy(run = null)
        send(Protocol.line("route", "p" to "", "to" to ""))
        send(Hub.messages.navigation ?: Navigation.NONE)
    }
    /** Die Uhr ist neu verbunden. */
    fun report() { draw(); line = null; s.run?.let { tell(it, false) } }

    // ---------- Uhr ----------
    fun fromWatch(j: JSONObject) {
        fun fail(text: String) = send(Protocol.line("dest", "s" to "fail", "msg" to text))
        when (j.getString("do")) {
            "list" -> offer((s.saved + s.recent).fold(emptyList()) { all, p -> if (all.any { it.same(p) }) all else all + p })
            "find" -> work("Suche läuft", ::fail) { offer(find(j.getString("q").take(200))) }
            "go" -> {
                val to = offered.getOrNull(j.getInt("i"))
                if (to == null || j.getInt("r") != offer) return fail("Die Liste ist veraltet. Bitte nochmal suchen.")
                go(to, Travel.of(j.optString("by"))) { if (it != null) fail(it) else send(Protocol.line("dest", "s" to "ok")) }
            }
            "cancel" -> cancel()
            "stop" -> stop()
        }
    }
    private fun offer(all: List<Place>) {
        offered = all.take(15)
        offer++
        fun clean(t: String) = Protocol.watchName(t).replace('|', ' ')
        send(Protocol.line("dest", "s" to "list", "r" to offer, "list" to offered.joinToString("\n") { Protocol.fit(clean(it.name), 120) + "|" + Protocol.fit(clean(it.detail), 160) }))
    }

    // ---------- Gespeicherte Strassen ----------
    /** [around] null: um den eigenen Standort. */
    fun load(around: Place?, km: Int) {
        if (region?.isActive == true) return
        s = s.copy(loading = Loading(0, 0, "Wird vorbereitet"), regionNote = null)
        region = scope.launch {
            var note: String? = null
            try {
                val at = around?.let { it.lat to it.lon } ?: phone.here()
                val have = withContext(Dispatchers.IO) { store.cells }
                val want = Cell.around(at.first, at.second, km.toDouble()).filter { it !in have }
                for ((i, c) in want.withIndex()) {
                    s = s.copy(loading = Loading(i, want.size, "Feld ${i + 1} von ${want.size}"))
                    var tries = 0
                    while (true) {
                        try { withContext(Dispatchers.IO) { store.save(c, phone.cell(c)) }; break }
                        catch (e: IOException) {
                            if (++tries > 4) throw Problem(if (e is Overpass.Busy) "Der Kartendienst ist gerade überlastet. Versuche es später nochmal, das Geladene bleibt." else "Die Verbindung zum Kartendienst fehlt. Das Geladene bleibt, du kannst später weitermachen.")
                            s = s.copy(loading = Loading(i, want.size, if (e is Overpass.Busy) "Der Kartendienst ist besetzt, gleich geht es weiter" else "Neuer Versuch"))
                            delay(15_000L * tries)
                        }
                    }
                    count()
                    delay(1000)                    // der Dienst ist gratis, darum in Ruhe
                }
                note = if (want.isEmpty()) "Diese Umgebung ist schon gespeichert." else "Die Umgebung ist gespeichert."
            } catch (e: CancellationException) { throw e }
            catch (e: Exception) { if (e !is Problem) Log.add("Karte: ${e.javaClass.simpleName}"); note = (e as? Problem)?.message ?: "Das Laden hat nicht geklappt." }
            finally { s = s.copy(loading = null, regionNote = note) }
            count()
        }
    }
    fun stopLoading() { region?.cancel() }
    fun clearRegion() { stopLoading(); scope.launch { region?.join(); withContext(Dispatchers.IO) { store.clear() }; s = s.copy(regionNote = null); count() } }

    class Android(private val context: Context, private val gps: Gps) : Phone {
        private var voice: TextToSpeech? = null
        private var ready = false
        private var wait: String? = null          // gesprochen, sobald die Stimme bereit ist
        private val audio = context.getSystemService(AudioManager::class.java)
        private val kind = AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build()
        private val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK).setAudioAttributes(kind).build()
        private val awake = context.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "SmartWatch:navigation").apply { setReferenceCounted(false) }

        override suspend fun here(): Pair<Double, Double> {
            if (!gps.allowed) throw Problem("Erlaube der Handy-App zuerst den genauen Standort (Seite Einstellungen).")
            if (!gps.enabled) throw Problem("Der Standort ist am Handy ausgeschaltet.")
            return gps.here()?.let { it.latitude to it.longitude } ?: throw Problem("Das Handy findet seinen Standort nicht. Versuche es draussen nochmal.")
        }
        override fun near() = gps.last(3600)?.let { it.latitude to it.longitude }
        override fun follow(use: ((Double, Double, Double) -> Unit)?) {
            gps.follow(use?.let { u -> { l: Location -> u(l.latitude, l.longitude, if (l.hasAccuracy()) l.accuracy.toDouble() else 20.0) } })
            if (use != null) awake.acquire(12 * 3600_000L) else if (awake.isHeld) awake.release()
        }
        override fun say(text: String) {
            val v = voice
            if (v == null) {
                wait = text
                voice = TextToSpeech(context) { result -> Hub.scope.launch { if (result == TextToSpeech.SUCCESS) prepare() else { Log.add("Ansage: keine Stimme"); voice = null } } }
            } else if (!ready) wait = text
            else {
                audio.requestAudioFocus(focus)
                if (v.speak(text, TextToSpeech.QUEUE_FLUSH, null, "ansage") != TextToSpeech.SUCCESS) { audio.abandonAudioFocusRequest(focus); close() }
            }
        }
        private fun prepare() {
            val v = voice ?: return
            if (v.setLanguage(java.util.Locale.GERMAN) < TextToSpeech.LANG_AVAILABLE) Log.add("Ansage: keine deutsche Stimme")
            v.setAudioAttributes(kind)
            v.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
                override fun onStart(id: String?) = Unit
                override fun onDone(id: String?) { audio.abandonAudioFocusRequest(focus) }
                @Deprecated("Deprecated in Java") override fun onError(id: String?) { audio.abandonAudioFocusRequest(focus) }
            })
            ready = true
            wait?.let { wait = null; say(it) }
        }
        private fun close() { voice?.shutdown(); voice = null; ready = false }
    }

    companion object {
        const val SAVED = "nav:saved"
        private const val RECENT = "nav:recent"
        private const val PAUSE = 20_000L
        private val CLOCK = DateTimeFormatter.ofPattern("HH:mm")
        private val POINT = Regex("(-?\\d{1,2}\\.\\d+)\\s*[,; ]\\s*(-?\\d{1,3}\\.\\d+)")
        fun places(text: String?): List<Place> = runCatching { JSONArray(text ?: "[]").let { a -> (0 until a.length()).map { Place.of(a.getJSONObject(it)) } } }.getOrDefault(emptyList())
    }
}
