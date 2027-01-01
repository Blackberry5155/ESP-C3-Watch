package io.github.blackberry5155.smartwatch

import kotlinx.coroutines.*
import java.io.File
import java.io.IOException

/** Ein Kartenbild von OpenStreetMap, 256 auf 256 Bildpunkte. */
data class MapTile(val z: Int, val x: Int, val y: Int) {
    val valid get() = z in 0..18 && x in 0 until (1 shl z) && y in 0 until (1 shl z)
    companion object {
        /** "16/34122/23064 16/34123/23064" */
        fun list(text: String) = text.split(' ').mapNotNull { one ->
            val p = one.split('/').mapNotNull(String::toIntOrNull)
            if (p.size == 3) MapTile(p[0], p[1], p[2]).takeIf(MapTile::valid) else null
        }.distinct().take(4)
    }
}

/**
 * Holt Kartenbilder für die Uhr, wenn sie kein WLAN hat. Gegenstück: map.cpp. Nur die, um die sie bittet: OpenStreetMap
 * erlaubt kein Herunterladen auf Vorrat. Läuft auf dem Haupt-Thread.
 */
class Tiles(private val folder: File, private val scope: CoroutineScope, private val download: (MapTile) -> ByteArray,
            private val deliver: suspend (List<Pair<MapTile, ByteArray>>) -> Unit, private val tell: (String) -> Unit) {
    private val network = Dispatchers.IO.limitedParallelism(2)
    private val loading = HashMap<MapTile, Deferred<Result<ByteArray>>>()
    private var wanted = emptyList<MapTile>()
    private var job: Job? = null

    /** Eine neue Bitte ersetzt die alte: Die Karte wurde inzwischen weitergeschoben. */
    fun ask(list: String) {
        wanted = MapTile.list(list)
        if (job?.isActive != true) job = scope.launch { while (wanted.isNotEmpty()) serve(wanted.also { wanted = emptyList() }) }
    }
    fun stop() { wanted = emptyList(); job?.cancel() }

    private suspend fun serve(tiles: List<MapTile>) {
        val left = tiles.associateWith { t -> loading.getOrPut(t) { scope.async(network) { runCatching { load(t) } } } }.toMutableMap()
        var trouble: Throwable? = null
        while (left.isNotEmpty() && wanted.isEmpty()) {
            val done = left.filterValues { it.isCompleted }
            if (done.isEmpty()) { delay(30); continue }
            left -= done.keys
            loading -= done.keys
            val results = done.map { it.key to it.value.await() }
            results.firstNotNullOfOrNull { it.second.exceptionOrNull() }?.let { trouble = it }
            val good = results.mapNotNull { (t, r) -> r.getOrNull()?.let { t to it } }
            if (good.isEmpty()) continue
            try { deliver(good) } catch (e: CancellationException) { throw e } catch (e: Exception) { trouble = e }
        }
        loading.values.removeAll { it.isCompleted }          // liegt schon im Zwischenspeicher
        val e = trouble ?: return
        Log.add("Karte: ${e.javaClass.simpleName} ${e.message?.take(80)}")
        tell(if (e is java.net.UnknownHostException) "Das Handy hat kein Internet für die Karte." else "Kartenbilder kommen nicht an, neuer Versuch folgt.")
    }

    private fun load(t: MapTile): ByteArray {
        val file = File(folder, "${t.z}_${t.x}_${t.y}.png")
        val old = System.currentTimeMillis() - file.lastModified() > DAYS * 86_400_000L
        if (file.exists() && !old) return file.readBytes()
        val fresh = try {
            download(t).also { if (it.size !in 9..MAX_BYTES || it[1] != 'P'.code.toByte() || it[2] != 'N'.code.toByte() || it[3] != 'G'.code.toByte()) throw IOException("kein Bild") }
        } catch (e: IOException) { return if (file.exists()) file.readBytes() else throw e }      // lieber etwas veraltet
        folder.mkdirs()
        val temp = File(folder, "${file.name}.neu")
        runCatching { temp.writeBytes(fresh); temp.renameTo(file); tidy() }                       // ohne Platz geht es auch
        return fresh
    }
    @Synchronized private fun tidy() {
        val all = folder.listFiles().orEmpty()
        var size = all.sumOf(File::length)
        if (size > ROOM) for (f in all.sortedBy(File::lastModified)) { if (size < ROOM * 3 / 4) break; size -= f.length(); f.delete() }
    }

    companion object {
        private const val DAYS = 30
        private const val MAX_BYTES = 300 * 1024             // wie in map.cpp
        private const val ROOM = 60_000_000L
        fun fromWeb(t: MapTile) = Http.open("https://tile.openstreetmap.org/${t.z}/${t.x}/${t.y}.png") { it.inputStream.readNBytes(MAX_BYTES + 1) }
    }
}
