package io.github.blackberry5155.smartwatch

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.ImageDecoder
import android.os.PowerManager
import android.provider.MediaStore
import android.webkit.MimeTypeMap
import androidx.core.content.FileProvider
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import java.io.File
import java.io.FileOutputStream
import java.nio.ByteBuffer
import java.nio.charset.CodingErrorAction
import java.security.MessageDigest

/** Eine Datei oder ein Ordner auf der SD-Karte der Uhr. [size] und [time] sind -1, wenn sie nicht bekannt sind. */
data class WatchFile(val path: String, val folder: Boolean = false, val size: Long = -1, val time: Long = -1) {
    val name get() = path.substringAfterLast('/')
    private val ending get() = name.substringAfterLast('.', "").lowercase()
    val music get() = ending in setOf("mp3", "wav", "m4a", "aac", "ogg", "opus", "flac")
    val picture get() = ending in setOf("jpg", "jpeg", "png", "gif", "webp", "bmp", "heic", "565")
    val mime: String get() = (if (ending == "565") null else MimeTypeMap.getSingleton().getMimeTypeFromExtension(ending)) ?: "application/octet-stream"
    /** Tag der letzten Änderung, falls die Uhr damals die Zeit kannte. */
    val day: String? get() {
        val d = (time shr 16).toInt()
        return if (time < 0 || (d shr 9) < 40) null else "%02d.%02d.%d".format(d and 31, d shr 5 and 15, 1980 + (d shr 9))
    }

    companion object {
        /** Antwort der Uhr auf LIST. Das zweite ist true, wenn es noch mehr gibt. */
        fun parse(folder: String, text: String): Pair<List<WatchFile>, Boolean> {
            val base = folder.trimEnd('/')
            val lines = text.lineSequence().map { it.split('\t') }.toList()
            return lines.mapNotNull { p ->
                if (p[0] == "D" && p.size == 2) WatchFile("$base/${p[1]}", true)
                else if (p[0] == "F" && p.size == 4) WatchFile("$base/${p[3]}", false, p[1].toLongOrNull() ?: return@mapNotNull null, p[2].toLongOrNull() ?: -1)
                else null
            } to lines.any { it[0] == "M" }
        }
        /** Ein Name, den die SD-Karte annimmt und den es dort noch nicht gibt. */
        fun free(wanted: String, used: Collection<String>): String {
            val clean = wanted.replace(Regex("[\\\\/:*?\"<>|\\p{Cntrl}]"), "_").trim(' ', '.').ifEmpty { "Datei" }
            val end = clean.substringAfterLast('.', "").let { if (it.isEmpty() || it.length > 8) "" else ".$it" }
            val base = clean.removeSuffix(end).cut(100).trimEnd(' ', '.').ifEmpty { "Datei" }
            return generateSequence(1) { it + 1 }.map { if (it == 1) base + end else "$base ($it)$end" }.first { n -> used.none { it.equals(n, true) } }
        }
        private fun String.cut(bytes: Int): String { var s = this; while (s.toByteArray().size > bytes) s = s.dropLast(if (s.last().isLowSurrogate()) 2 else 1); return s }
        fun size(bytes: Long) = if (bytes < 1000) "$bytes Bytes" else if (bytes < 1_000_000) "${bytes / 1000} KB" else "%d,%d MB".format(bytes / 1_000_000, bytes / 100_000 % 10)
    }
}

/** Alles rund um die SD-Karte der Uhr. Läuft auf dem Haupt-Thread. Gegenstücke: transfer.cpp und files.cpp */
class WatchFiles(private val context: Context, private val scope: CoroutineScope, private val link: Link, private val player: Player) {
    interface Link {
        val ready: Boolean
        suspend fun list(folder: String): String
        suspend fun get(path: String, from: Long, store: (ByteArray) -> Unit, progress: (Long, Long) -> Unit): Boolean
        suspend fun put(path: String, bytes: ByteArray, progress: (Float) -> Unit)
        suspend fun delete(path: String)
        /** Hinweis im offenen Fenster der Uhr. */
        fun tell(text: String)
    }
    /** Eine Übertragung; es gibt immer nur eine. */
    data class Work(val text: String, val name: String, val progress: Float?, val upload: Boolean = false)
    sealed class Look {
        class Picture(val bitmap: Bitmap) : Look()
        class Text(val text: String) : Look()
        data object None : Look()
    }
    data class State(
        val shown: Boolean = false, val folder: String = "/", val files: List<WatchFile>? = null, val more: Boolean = false, val error: String? = null,
        val file: WatchFile? = null, val look: Look? = null, val work: Work? = null
    )
    val state = MutableStateFlow(State())
    private var reading: Job? = null
    private var working: Job? = null
    private val power = context.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "SmartWatch:dateien").apply { setReferenceCounted(false) }

    // ---------- Durchsehen ----------
    fun open(folder: String = "/") {
        state.update { State(true, folder, work = it.work) }
        reading?.cancel()
        reading = scope.launch {
            try {
                if (!link.ready) throw Problem(AWAY)
                val (files, more) = WatchFile.parse(folder, link.list(folder))
                state.update { it.copy(files = files, more = more) }
            } catch (e: CancellationException) { throw e } catch (e: Exception) { state.update { it.copy(error = reason(e)) } }
        }
    }
    fun reload() = open(state.value.folder)
    fun choose(f: WatchFile) { if (f.folder) open(f.path) else state.update { it.copy(file = f, look = null) } }
    /** Von der Datei in den Ordner, dann Ordner um Ordner zurück, zuletzt schliessen. */
    fun back() {
        val s = state.value
        when {
            s.file != null -> state.update { it.copy(file = null, look = null) }
            s.folder == "/" -> { reading?.cancel(); state.update { State(work = it.work) } }
            else -> open(s.folder.substringBeforeLast('/').ifEmpty { "/" })
        }
    }

    // ---------- Aufträge der App ----------
    fun show(f: WatchFile) = work("Wird geladen", f.name) {
        val local = fetch(f)
        val look = withContext(Dispatchers.IO) { look(local, f) }
        state.update { if (it.file == f) it.copy(look = look) else it }
    }
    fun play(f: WatchFile) = work("Wird geladen", f.name) { player.play(fetch(f), f.name.substringBeforeLast('.')) }
    fun save(f: WatchFile) = work("Wird geladen", f.name) { keep(fetch(f), f); Hub.toast(SAVED) }
    fun share(f: WatchFile) = work("Wird geladen", f.name) {
        val uri = FileProvider.getUriForFile(context, context.packageName + ".dateien", fetch(f))
        val send = Intent(Intent.ACTION_SEND).setType(f.mime).putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        send.clipData = android.content.ClipData.newRawUri(f.name, uri)
        context.startActivity(Intent.createChooser(send, "Datei teilen").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
    fun delete(f: WatchFile) {
        scope.launch {
            try {
                if (!link.ready) throw Problem(AWAY)
                link.delete(f.path)
                if (state.value.shown) open(f.path.substringBeforeLast('/').ifEmpty { "/" })
            } catch (e: CancellationException) { throw e } catch (e: Exception) { Hub.toast(reason(e)) }
        }
    }
    /** Lädt eine Datei vom Handy in den offenen Ordner. */
    fun upload(wanted: String, read: () -> ByteArray) {
        val s = state.value
        val name = WatchFile.free(wanted, s.files?.map { it.name } ?: return)
        work("Wird auf die Uhr geladen", name, true) {
            val bytes = withContext(Dispatchers.IO) { read() }
            val path = s.folder.trimEnd('/') + "/" + name
            if (path.toByteArray().size > 400) throw Problem("Der Ordner liegt zu tief für diese Datei.")
            link.put(path, bytes, ::progress)
            if (state.value.run { shown && folder == s.folder && file == null }) open(s.folder)
        }
    }
    fun cancel() { working?.cancel() }

    /** An der Uhr gewählt: hier abspielen oder speichern. */
    fun fromWatch(action: String, f: WatchFile) {
        if (state.value.work?.upload == true) return link.tell("Gerade wird eine Datei auf die Uhr geladen.")
        link.tell("Wird aufs Handy geladen...")
        work("Wird geladen", f.name, tell = true) {
            val local = fetch(f)
            if (action == "play") { player.play(local, f.name.substringBeforeLast('.')); link.tell("Spielt am Handy. Steuern geht in der App Musik.") }
            else { keep(local, f); link.tell(SAVED) }
        }
    }

    private fun progress(part: Float) = state.update { s -> s.copy(work = s.work?.copy(progress = part)) }
    private fun work(text: String, name: String, upload: Boolean = false, tell: Boolean = false, act: suspend () -> Unit) {
        val before = working
        before?.cancel()
        working = scope.launch {
            before?.join()                        // sein Aufräumen soll unsere Anzeige nicht löschen
            state.update { it.copy(work = Work(text, name, null, upload)) }
            try { runCatching { power.acquire(60 * 60_000) }; act() }
            catch (e: CancellationException) { if (tell) link.tell("Abgebrochen."); throw e }
            catch (e: Exception) { if (tell) link.tell(reason(e)); if (!tell || state.value.shown) Hub.toast(reason(e)) }
            finally { runCatching { power.release() }; state.update { it.copy(work = null) } }
        }
    }
    private fun reason(e: Exception): String {
        if (e !is Problem && e !is IllegalStateException) Log.add("Dateien: ${e.javaClass.simpleName}")
        return if (e is Problem || e is IllegalStateException) e.message ?: FAILED else if (e is java.io.IOException) "Auf dem Handy ist kein Platz mehr." else FAILED
    }

    // ---------- Zwischenspeicher ----------
    private val cache get() = File(context.cacheDir, "uhr")
    /** Fertig geladen, oder null. */
    fun local(f: WatchFile): File? = place(f).takeIf { it.isFile && f.size >= 0 }
    private fun place(f: WatchFile): File {
        val key = MessageDigest.getInstance("SHA-256").digest("${f.path}|${f.size}|${f.time}".toByteArray()).take(8).joinToString("") { "%02x".format(it) }
        return File(File(cache, key), WatchFile.free(f.name, emptyList()))      // der Name kommt von der Uhr: kein Weg in andere Ordner
    }
    /** Holt die Datei von der Uhr. Ein abgebrochener Versuch geht dort weiter, wo er aufgehört hat. */
    private suspend fun fetch(f: WatchFile): File = withContext(Dispatchers.IO) {
        val target = place(f)
        val folder = target.parentFile!!
        if (local(f) != null) { folder.setLastModified(System.currentTimeMillis()); return@withContext target }
        if (!link.ready) throw Problem(AWAY)
        if (f.size > LIMIT) throw Problem("Die Datei ist zu gross für Bluetooth. Nimm dafür die SD-Karte heraus.")
        tidy(maxOf(f.size, 0))
        folder.mkdirs()
        folder.setLastModified(System.currentTimeMillis())
        val part = File(folder, ".teil")
        if (f.size < 0 || part.length() > f.size) part.delete()
        FileOutputStream(part, true).use { out ->
            while (!link.get(f.path, part.length(), out::write) { have, all ->
                    if (all > LIMIT) error("Die Datei ist zu gross für Bluetooth.")
                    progress(if (all == 0L) 1f else have.toFloat() / all)
                }) ensureActive()
        }
        if (f.size >= 0 && part.length() != f.size) { part.delete(); throw Problem("Die Datei hat sich geändert. Versuche es noch einmal.") }
        target.delete()
        if (!part.renameTo(target)) throw Problem(FAILED)
        target
    }
    private fun tidy(more: Long) {
        val all = cache.listFiles().orEmpty().sortedByDescending { it.lastModified() }
        var sum = more
        for (d in all) { sum += d.listFiles().orEmpty().sumOf { it.length() }; if (sum > KEEP && d != player.file?.parentFile) d.deleteRecursively() }
    }
    private suspend fun keep(local: File, f: WatchFile) = withContext(Dispatchers.IO) {
        val all = context.contentResolver
        val uri = all.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, ContentValues().apply {
            put(MediaStore.Downloads.DISPLAY_NAME, local.name)
            put(MediaStore.Downloads.MIME_TYPE, f.mime)
            put(MediaStore.Downloads.RELATIVE_PATH, "Download/SmartWatch")
            put(MediaStore.Downloads.IS_PENDING, 1)
        }) ?: throw Problem("Das Handy nimmt die Datei nicht an.")
        try {
            (all.openOutputStream(uri) ?: throw Problem(FAILED)).use { out -> local.inputStream().use { it.copyTo(out) } }
            all.update(uri, ContentValues().apply { put(MediaStore.Downloads.IS_PENDING, 0) }, null, null)
        } catch (e: Exception) { all.delete(uri, null, null); throw e }
    }

    companion object {
        const val FIRMWARE = "2.8.0"
        const val MAX_UPLOAD = 50 * 1024 * 1024
        private const val LIMIT = 200L * 1024 * 1024
        private const val KEEP = 500L * 1024 * 1024
        private const val MAX_TEXT = 200_000
        private const val AWAY = "Die Uhr ist nicht verbunden. Drücke ihre BOOT-Taste."
        private const val FAILED = "Das hat nicht geklappt."
        private const val SAVED = "Gespeichert unter Downloads, SmartWatch."

        fun look(file: File, f: WatchFile): Look {
            if (f.name.endsWith(".565", true)) return background(file)?.let(Look::Picture) ?: Look.None
            if (f.picture) return try {
                Look.Picture(ImageDecoder.decodeBitmap(ImageDecoder.createSource(file)) { decoder, info, _ ->
                    decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
                    decoder.setTargetSampleSize(maxOf(1, maxOf(info.size.width, info.size.height) / 2048))
                })
            } catch (e: Exception) { Look.None }
            return text(file.inputStream().use { it.readNBytes(MAX_TEXT) })?.let(Look::Text) ?: Look.None
        }
        /** Ein Hintergrundbild der Uhr, siehe [Pictures.raw]. */
        private fun background(file: File): Bitmap? {
            if (file.length() != Pictures.WIDTH * Pictures.HEIGHT * 2L) return null
            val b = file.readBytes()
            val dots = IntArray(b.size / 2) { i ->
                val c = (b[i * 2].toInt() and 255 shl 8) or (b[i * 2 + 1].toInt() and 255)
                (255 shl 24) or ((c shr 11) * 255 / 31 shl 16) or ((c shr 5 and 63) * 255 / 63 shl 8) or ((c and 31) * 255 / 31)
            }
            return Bitmap.createBitmap(dots, Pictures.WIDTH, Pictures.HEIGHT, Bitmap.Config.ARGB_8888)
        }
        /** null: kein Text. Nicht gültiges UTF-8 gilt als alte Windows-Datei. */
        fun text(bytes: ByteArray, part: Boolean = bytes.size == MAX_TEXT): String? {
            if (bytes.any { it in 0..8 || it in 14..26 }) return null
            for (cut in 0..if (part) 3 else 0) runCatching {      // am Ende kann ein Zeichen abgeschnitten sein
                val whole = ByteBuffer.wrap(bytes, 0, maxOf(0, bytes.size - cut))
                return Charsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT).decode(whole).toString().removePrefix("\uFEFF")
            }
            return String(bytes, charset("windows-1252"))
        }
    }
}
