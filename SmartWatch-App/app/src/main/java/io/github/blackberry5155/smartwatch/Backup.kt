package io.github.blackberry5155.smartwatch

import android.content.SharedPreferences
import android.graphics.BitmapFactory
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.time.LocalDate
import java.time.format.DateTimeFormatter

/** Alle Einstellungen in einer Datei. Nicht dabei: die PIN, Nachrichten, Kontakte und die Kopplung. */
class Backup(private val store: SharedPreferences, private val pictures: Pictures, private val custom: Customizer, private val battery: BatteryLog) {
    /** Geprüfter Inhalt einer Datei, bereit zum Übernehmen. */
    class Content(val date: String, val look: Look?, val pictures: Map<String, ByteArray>, val steps: Map<String, Int>, val battery: String, val app: JSONObject)

    fun write(today: LocalDate = LocalDate.now()): String {
        val app = JSONObject()
        for ((k, v) in store.all) if (k == "dnd" || k == "branch" || k == Navigator.SAVED || k.startsWith("app:")) app.put(k, v)
        val images = JSONObject()
        for (id in pictures.own()) pictures.png(id)?.let { images.put(id, Base64.encodeToString(it, Base64.NO_WRAP)) }
        return JSONObject().put("type", TYPE).put("version", 1).put("date", today.format(DateTimeFormatter.ISO_DATE))
            .put("look", custom.state.value.look?.let { JSONObject(it.fields()) }).put("pictures", images)
            .put("steps", JSONObject(store.getString("steps", null) ?: "{}")).put("battery", battery.text()).put("app", app).toString(1)
    }

    fun read(text: String): Content {
        val j = runCatching { JSONObject(text) }.getOrNull()
        if (j?.optString("type") != TYPE) throw Problem("Das ist keine Sicherung dieser App.")
        if (j.optInt("version") > 1) throw Problem("Diese Sicherung stammt von einer neueren App. Bitte zuerst die App aktualisieren.")
        val images = mutableMapOf<String, ByteArray>()
        j.optJSONObject("pictures")?.let { all ->
            for (id in all.keys()) {
                // Nur Bilder in der Grösse des Displays, deren Name zum Inhalt passt
                val png = runCatching { Base64.decode(all.getString(id), Base64.DEFAULT) }.getOrNull() ?: continue
                val size = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                BitmapFactory.decodeByteArray(png, 0, png.size, size)
                if (size.outWidth != Pictures.WIDTH || size.outHeight != Pictures.HEIGHT) continue
                val image = BitmapFactory.decodeByteArray(png, 0, png.size) ?: continue
                if (Pictures.name(image) == id) images[id] = png
            }
        }
        val steps = j.optJSONObject("steps")?.let { all -> all.keys().asSequence().filter(StepHistory::valid).associateWith { all.optInt(it).coerceIn(0, 200_000) } }.orEmpty()
        val look = j.optJSONObject("look")?.let { l ->
            val known = images.keys + pictures.own() + Pictures.DESIGNS.keys
            Look.from(l).clean().let { if (it.bg.isEmpty() || it.bg in known) it else it.copy(bg = "") }
        }
        return Content(Protocol.watchName(j.optString("date")).take(10), look, images, steps, j.optString("battery"), j.optJSONObject("app") ?: JSONObject())
    }

    /** Ersetzt die Einstellungen. Schritte und Akkuverlauf kommen zu den vorhandenen dazu. */
    fun apply(c: Content, addSteps: (Map<String, Int>) -> Unit) {
        for ((id, png) in c.pictures) pictures.put(id, png)
        store.edit().apply {
            for (k in c.app.keys()) when {
                k == "dnd" || k.startsWith("app:") -> putBoolean(k, c.app.optBoolean(k, true))
                k == Navigator.SAVED -> putString(k, JSONArray(Navigator.places(c.app.optString(k)).map { it.json() }).toString())
                k == "branch" -> putString(k, c.app.optString(k))
            }
        }.apply()
        addSteps(c.steps)
        battery.add(c.battery)
        c.look?.let(custom::restore)
    }
    private companion object { const val TYPE = "smartwatch-sicherung" }
}
