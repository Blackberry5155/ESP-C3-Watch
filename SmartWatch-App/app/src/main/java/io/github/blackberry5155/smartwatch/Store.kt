package io.github.blackberry5155.smartwatch

import android.content.SharedPreferences
import androidx.annotation.DrawableRes
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.unit.dp
import org.json.JSONObject

/**
 * Eine App der Uhr. Ab Firmware [CATALOG] schickt die Uhr die Liste ihrer Apps selbst, samt Symbol: Eine neue App auf der Uhr
 * braucht keine neue Handy-App. [BUILT_IN] gilt für ältere Firmware und bringt die Symbole der ersten Apps mit.
 */
class WatchApp(val id: String, val name: String, val about: String, val color: Int, @param:DrawableRes val icon: Int = 0, val drawn: ImageVector? = null) {
    /** Dort koppelt und verstellt man die Uhr; darum lassen sie sich nicht entfernen. */
    val fixed get() = id == "more" || id == "settings"

    companion object {
        const val FIRMWARE = "2.5.0"
        /** Ab dieser Firmware schickt die Uhr ihre Liste. */
        const val CATALOG = "2.17.0"
        val BUILT_IN = listOf(
            WatchApp("messages", "Nachrichten", "WhatsApp und Signal lesen und schreiben", 0x1F6FEB, R.drawable.ic_app_messages),
            WatchApp("ai", "Gemini", "Fragen sprechen oder tippen", 0x6A4BD8, R.drawable.ic_app_ai),
            WatchApp("nav", "Navigation", "Ziele suchen, Abbiegehinweise und Karte", 0x1E8E4A, R.drawable.ic_app_nav),
            WatchApp("speed", "Tempo", "Tacho mit dem GPS des Handys", 0xC23B3B, R.drawable.ic_app_speed),
            WatchApp("music", "Musik", "Handy steuern oder Lieder von der SD-Karte über die Uhr hören", 0xD0427F, R.drawable.ic_app_music),
            WatchApp("timer", "Stoppuhr", "Zeit stoppen", 0xD9822B, R.drawable.ic_app_timer),
            WatchApp("alarm", "Wecker", "Bis zu 8 Wecker, vibriert auch aus dem Schlaf", 0xE0512F, R.drawable.ic_app_alarm),
            WatchApp("light", "Licht", "Taschenlampe in Weiss oder Rot", 0xB98A00, R.drawable.ic_app_light),
            WatchApp("calc", "Rechner", "Grundrechenarten mit Klammern", 0x3D6E8F, R.drawable.ic_app_calc),
            WatchApp("notes", "Notizen", "Listen zum Abhaken, am Handy geschrieben", 0xA8761E, R.drawable.ic_app_notes),
            WatchApp("weather", "Wetter", "Vorhersage für 7 Tage", 0x2C8FD6, R.drawable.ic_app_weather),
            WatchApp("calendar", "Kalender", "Termine der nächsten 7 Tage", 0xB5394E, R.drawable.ic_app_calendar),
            WatchApp("camera", "Kamera", "Löst die Kamera am Handy aus", 0x4B5563, R.drawable.ic_app_camera),
            WatchApp("dice", "Würfel", "Ein oder zwei Würfel, dazu Münzwurf", 0x7A4BB0, R.drawable.ic_app_dice),
            WatchApp("snake", "Snake", "Spiel, mit Wischen gesteuert", 0x2E7D32, R.drawable.ic_app_snake),
            WatchApp("2048", "2048", "Zahlen zusammenschieben", 0xC46A1B, R.drawable.ic_app_merge),
            WatchApp("timers", "Timer", "Mehrere Timer mit Namen", 0x9A5B13, R.drawable.ic_app_timers),
            WatchApp("files", "Dateien", "SD-Karte: Bilder, Texte und Musik", 0x3B6EA8, R.drawable.ic_app_files),
            WatchApp("draw", "Zeichnen", "Mit dem Finger malen, speichert auf die SD-Karte", 0xC2417A, R.drawable.ic_app_draw),
            WatchApp("web", "Browser", "Webseiten lesen über das WLAN der Uhr", 0x1D7FA8, R.drawable.ic_app_web),
            WatchApp("recorder", "Mikrofon", "Aufnehmen, anhören und aufs Handy kopieren", 0xB3373C, R.drawable.ic_app_recorder),
            WatchApp("more", "Mehr", "Koppeln, Akku, Update und Version", 0x0F8B8D, R.drawable.ic_app_more),
            WatchApp("settings", "Optionen", "Einstellungen der Uhr", 0x5A5A62, R.drawable.ic_settings)
        )
        /** Was die Uhr am Anfang zeigt. */
        val FIRST = listOf("messages", "ai", "nav", "speed", "music", "timer", "timers", "alarm", "light", "files", "web", "recorder", "more", "settings")
        /** Apps, die erst mit einer neueren Firmware kamen als [FIRMWARE]. */
        val SINCE = mapOf("timers" to Look.FIRMWARE, "files" to WatchFiles.FIRMWARE, "draw" to "2.10.0", "web" to "2.13.0", "recorder" to "2.16.0")
        /** Die Liste der Uhr, null: noch keine bekommen. */
        var fromWatch by mutableStateOf<List<WatchApp>?>(null)
        val ALL get() = fromWatch ?: BUILT_IN
        fun fits(id: String, firmware: String?) = fromWatch != null || SINCE[id]?.let { firmware == null || firmware.isNotEmpty() && !Protocol.isNewer(it, firmware) } != false
        fun of(id: String) = ALL.firstOrNull { it.id == id }
        private val ID = Regex("[a-z0-9_-]{1,24}")
        fun valid(id: String) = ID.matches(id)

        /** Liest die Zeile „apps“ der Uhr; null, wenn sie nicht zu brauchen ist. */
        fun parse(j: JSONObject): List<WatchApp>? {
            val all = j.optJSONArray("v") ?: return null
            val apps = (0 until minOf(all.length(), 200)).mapNotNull { i ->
                val a = all.optJSONObject(i) ?: return@mapNotNull null
                val id = a.optString("id")
                val name = Protocol.watchName(a.optString("n")).take(30)
                if (!valid(id) || name.isEmpty()) return@mapNotNull null
                WatchApp(id, name, Protocol.watchName(a.optString("a")).take(120), a.optString("c").toIntOrNull(16)?.and(0xFFFFFF) ?: 0x5A5A62,
                    BUILT_IN.firstOrNull { it.id == id }?.icon ?: 0, draw(a.optString("p")))
            }.distinctBy { it.id }
            return apps.takeIf { list -> list.count { it.fixed } == 2 }
        }
        /** Ein SVG-Pfad in 24 x 24 als weisse Linie, wie die eigenen Symbole. */
        private fun draw(path: String): ImageVector? = if (path.isEmpty() || path.length > 2000) null else runCatching {
            ImageVector.Builder(defaultWidth = 24.dp, defaultHeight = 24.dp, viewportWidth = 24f, viewportHeight = 24f)
                .addPath(addPathNodes(path).also { require(it.isNotEmpty()) }, stroke = SolidColor(Color.White), strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round).build()
        }.getOrNull()

        /** Neue Apps kommen vor „Mehr“ und „Optionen“, solange diese am Schluss stehen. */
        fun add(apps: List<String>, id: String): List<String> {
            if (id in apps) return apps
            val end = apps.size - apps.takeLastWhile { of(it)?.fixed == true }.size
            return apps.take(end) + id + apps.drop(end)
        }
        fun move(apps: List<String>, from: Int, to: Int) = apps.toMutableList().apply { add(to.coerceIn(0, size - 1), removeAt(from)) }.toList()
    }
}

/** Merkt sich die Liste der Uhr, damit man die Apps auch einrichten kann, während sie schläft. */
class WatchApps(private val store: SharedPreferences) {
    /** Kennzeichen der gespeicherten Liste. Die Uhr schickt ihre nur, wenn sie eine andere hat. */
    var mark = ""; private set
    init { store.getString(KEY, null)?.let { runCatching { use(JSONObject(it)) } } }

    private fun use(j: JSONObject): Boolean {
        val apps = WatchApp.parse(j) ?: return false
        WatchApp.fromWatch = apps
        mark = j.optString("r").take(20)
        return true
    }
    fun report(j: JSONObject) { if (use(j)) store.edit().putString(KEY, j.toString()).apply() else Log.add("Uhr: Liste der Apps unlesbar") }
    fun forget() { mark = ""; WatchApp.fromWatch = null; store.edit().remove(KEY).apply() }
    /** Ältere Firmware schickt keine Liste: Dann gilt wieder die eigene. */
    fun firmware(version: String) { if (WatchApp.fromWatch != null && Protocol.isNewer(WatchApp.CATALOG, version.ifEmpty { "0" })) forget() }
    private companion object { const val KEY = "watchApps" }
}
