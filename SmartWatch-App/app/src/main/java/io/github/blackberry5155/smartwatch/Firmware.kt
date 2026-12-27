package io.github.blackberry5155.smartwatch

import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import org.json.JSONArray
import java.security.MessageDigest

/** Firmware der Uhr: Versionen auf GitHub oder eine eigene Datei. */
object Firmware {
    const val REPO = "Blackberry5155/ESP-C3-Watch"
    private const val MAX = 3 * 1024 * 1024      // Grösse des Programmbereichs (app3M_fat9M_16MB)

    const val MAIN = "main"
    private const val BRANCH = "branch/"

    data class Release(val version: String, val date: String, val notes: String, val url: String, val size: Int, val sha256: String?, val branch: String? = null)
    sealed interface State {
        data object Idle : State
        data class Busy(val text: String, val progress: Float?) : State
        data class Done(val ok: Boolean, val text: String) : State
    }
    val state = MutableStateFlow<State>(State.Idle)
    private var job: Job? = null

    /** Die Uhr hat Releases „v2.1.0“ mit .bin, die Handy-App „app-1.2.0“ mit .apk. */
    fun parse(json: String, tag: String = "v", type: String = ".bin"): List<Release> {
        val all = JSONArray(json)
        return (0 until all.length()).map(all::getJSONObject).filter { !it.optBoolean("draft") && it.getString("tag_name").startsWith(tag) }.mapNotNull { r ->
            val assets = r.getJSONArray("assets")
            val bin = (0 until assets.length()).map(assets::getJSONObject).firstOrNull { it.getString("name").endsWith(type) } ?: return@mapNotNull null
            Release(r.getString("tag_name").removePrefix(tag), r.optString("published_at").take(10), r.optString("body").trim(),
                bin.getString("browser_download_url"), bin.getInt("size"),
                bin.optString("digest").takeIf { it.startsWith("sha256:") }?.removePrefix("sha256:"))
        }.sortedWith { a, b -> if (Protocol.isNewer(a.version, b.version)) -1 else if (Protocol.isNewer(b.version, a.version)) 1 else 0 }
    }
    /** Vorabversionen „branch/<Name>“ mit dem neusten Stand jedes Branches. Die Version steht im Dateinamen. */
    fun branches(json: String): List<Release> {
        val all = JSONArray(json)
        val files = (0 until all.length()).map(all::getJSONObject).associate { it.getString("tag_name").removePrefix(BRANCH) to it.getJSONArray("assets") }
        return parse(json, BRANCH).map { r ->
            val name = files.getValue(r.version).getJSONObject(0).getString("name")
            r.copy(version = name.removePrefix("SmartWatch-").removeSuffix(".bin"), branch = r.version)
        }.sortedBy { it.branch!!.lowercase() }
    }
    class Releases(val watch: List<Release>, val app: List<Release>, val branches: List<Release>)
    suspend fun releases() = withContext(Dispatchers.IO) {
        val json = Http.text("https://api.github.com/repos/$REPO/releases?per_page=100")
        Releases(parse(json), parse(json, "app-", ".apk"), branches(json))
    }

    /** Liefert null, wenn die Datei ein Programm für diese Uhr sein kann. */
    fun problem(b: ByteArray): String? {
        fun at(i: Int) = b[i].toInt() and 255
        return when {
            b.size < 100_000 || at(0) != 0xE9 -> "Das ist keine Firmware-Datei."
            at(12) != 9 || at(13) != 0 -> "Diese Datei ist für einen anderen Chip, nicht für den ESP32-S3."
            // Kennung der App-Beschreibung; fehlt bei einem Komplett-Abbild mit Bootloader
            at(32) != 0x32 || at(33) != 0x54 || at(34) != 0xCD || at(35) != 0xAB -> "Das ist ein Komplett-Abbild für das Kabel. Nimm die Datei SmartWatch.ino.bin."
            b.size > MAX -> "Die Datei ist zu gross für die Uhr."
            else -> null
        }
    }

    fun install(version: String, load: suspend ((Float) -> Unit) -> ByteArray) {
        if (job?.isActive == true) return
        job = Hub.scope.launch {
            state.value = State.Busy("Datei wird geladen", null)
            val unprotected = Hub.watch.value.trust == Trust.OLD
            state.value = try {
                val image = withContext(Dispatchers.IO) { load { state.value = State.Busy("Datei wird geladen", it) } }
                problem(image)?.let { throw Problem(it) }
                if (!Hub.ble.ready) throw Problem("Die Uhr ist nicht verbunden.")
                state.value = State.Busy("Bitte an der Uhr bestätigen", null)
                Hub.ble.send(Protocol.line("update", "v" to version))
                delay(500)
                Hub.ble.update(image, {
                    state.value = State.Busy(if (Hub.watch.value.firmware.isNullOrEmpty()) "Öffne an der Uhr: Mehr, dann Update" else "Bitte an der Uhr bestätigen", null)
                }) { state.value = State.Busy("Wird auf die Uhr übertragen", it) }
                State.Done(true, "Fertig. Die Uhr startet neu." + if (unprotected) " Danach musst du sie einmal koppeln: Seite Uhr." else "")
            } catch (e: CancellationException) {
                State.Done(false, "Abgebrochen. Auf der Uhr läuft weiter die bisherige Version.")
            } catch (e: Exception) {
                Log.add("Update: ${e.message}")
                State.Done(false, (e.message ?: "Unbekannter Fehler") + "\nAuf der Uhr läuft weiter die bisherige Version.")
            }
        }
    }
    fun cancel() { job?.cancel() }

    /** Nur Dateien aus den Releases dieses Repositorys, und nur mit Prüfsumme. */
    fun checkSource(r: Release) {
        if (!r.url.startsWith("https://github.com/$REPO/releases/download/") || r.sha256?.length != 64) throw Problem("Zu dieser Version fehlt die Prüfsumme von GitHub. Sie wird nicht installiert.")
    }

    fun download(r: Release, max: Int = MAX, progress: (Float) -> Unit): ByteArray {
        checkSource(r)
        if (r.size !in 1..max) throw Problem("Die Datei auf GitHub ist zu gross.")
        val data = try {
            Http.open(r.url) { c ->
                val out = java.io.ByteArrayOutputStream(r.size)
                val buffer = ByteArray(16384)
                c.inputStream.use { input ->
                    while (true) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        out.write(buffer, 0, n)
                        if (out.size() > max + 1) break
                        progress((out.size().toFloat() / r.size).coerceAtMost(1f))
                    }
                }
                out.toByteArray()
            }
        } catch (e: java.io.IOException) { throw Problem("Das Herunterladen hat nicht geklappt. Hast du Internet?") }
        val sum = MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }
        if (data.size != r.size || !sum.equals(r.sha256, true)) throw Problem("Die Datei kam beschädigt an. Versuche es noch einmal.")
        return data
    }
}
