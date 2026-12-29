package io.github.blackberry5155.smartwatch

import android.content.Context
import android.graphics.*
import android.net.Uri
import kotlinx.coroutines.*
import java.io.ByteArrayOutputStream

/**
 * Fotos aus Mitteilungen. Android erlaubt den Zugriff nur, solange die Mitteilung da ist, darum liegt gleich eine kleinere
 * Fassung bereit: nur im Arbeitsspeicher und nur die neusten. Zur Uhr geht das Foto erst, wenn man es dort antippt: zuerst so
 * gross wie das Display, die ganze Fassung erst zum Vergrössern.
 */
class Photos(private val context: Context, private val scope: CoroutineScope, private val send: (String) -> Unit, private val deliver: suspend (Long, ByteArray) -> Unit) {
    private val kept = LinkedHashMap<Long, ByteArray>()
    private val loading = HashSet<Long>()
    private var job: Job? = null

    /** [ready] kommt, sobald das Foto bereitliegt. Geht es nicht, versucht es die nächste Aktualisierung der Mitteilung wieder. */
    fun offer(id: Long, source: () -> Bitmap?, ready: () -> Unit) {
        if (id in kept || !loading.add(id)) return
        scope.launch {
            try {
                val jpeg = withContext(Dispatchers.IO) { source()?.let(::large) } ?: return@launch
                kept[id] = jpeg
                if (kept.size > MAX) kept.remove(kept.keys.first())
                ready()
            } catch (e: CancellationException) { throw e
            } catch (e: Throwable) { Log.add("Foto: ${e.javaClass.simpleName}")      // auch zu wenig Speicher
            } finally { loading -= id }
        }
    }

    /** Die Uhr hat es geöffnet, mit [big] vergrössert. */
    fun show(id: Long, big: Boolean = false) {
        val jpeg = kept[id] ?: return send(Protocol.line("photo", "p" to id, "msg" to "Das Foto ist nicht mehr da. Am Handy kannst du es ansehen."))
        val before = job
        job = scope.launch {
            before?.cancelAndJoin()              // an der Uhr ist nur eines offen
            try { deliver(id, if (big) jpeg else withContext(Dispatchers.Default) { small(BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size)) }) } catch (e: CancellationException) { throw e } catch (e: Exception) {
                Log.add("Foto: ${e.message}")
                send(Protocol.line("photo", "p" to id, "msg" to "Das Foto kam nicht an. Versuch es noch einmal."))
            }
        }
    }

    /** Bei einem bewegten Bild nur das erste. */
    fun open(uri: Uri): Bitmap {
        val data = context.contentResolver.openInputStream(uri)?.use { it.readNBytes(32 * 1024 * 1024) } ?: throw java.io.IOException("leer")
        return ImageDecoder.decodeBitmap(ImageDecoder.createSource(data)) { decoder, info, _ ->
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            val (w, h) = fitLarge(info.size.width, info.size.height)
            decoder.setTargetSize(w, h)
        }
    }

    companion object {
        const val WIDTH = 362                    // gleich in files.cpp
        const val HEIGHT = 400
        private const val DOTS = 1_000_000       // Bildpunkte zum Vergrössern, gleich in files.cpp
        private const val MAX_BYTES = 390_000    // photo.cpp nimmt 400000
        private const val MAX = 40

        fun fit(w: Int, h: Int): Pair<Int, Int> {
            val scale = minOf(1f, WIDTH.toFloat() / w, HEIGHT.toFloat() / h)
            return maxOf(8, (w * scale).toInt()) to maxOf(8, (h * scale).toInt())
        }
        fun fitLarge(w: Int, h: Int): Pair<Int, Int> {
            val scale = minOf(1.0, Math.sqrt(DOTS.toDouble() / w / h), 8000.0 / w, 8000.0 / h)
            return maxOf(8, (w * scale).toInt()) to maxOf(8, (h * scale).toInt())
        }
        /** JPEG in der Grösse des Displays. */
        fun small(photo: Bitmap) = fit(photo.width, photo.height).let { (w, h) -> jpeg(photo, w, h) }
        /** JPEG zum Vergrössern. */
        fun large(photo: Bitmap) = fitLarge(photo.width, photo.height).let { (w, h) -> jpeg(photo, w, h) }
        private fun jpeg(photo: Bitmap, w: Int, h: Int): ByteArray {
            val out = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            val soft = if (photo.config == Bitmap.Config.HARDWARE) photo.copy(Bitmap.Config.ARGB_8888, false) else photo
            Canvas(out).apply {
                drawColor(Color.BLACK)           // für durchsichtige Sticker
                drawBitmap(soft, null, Rect(0, 0, w, h), Paint(Paint.FILTER_BITMAP_FLAG))
            }
            for (quality in listOf(85, 70, 50)) {
                val bytes = ByteArrayOutputStream().also { out.compress(Bitmap.CompressFormat.JPEG, quality, it) }.toByteArray()
                if (bytes.size <= MAX_BYTES) return bytes
            }
            return ByteArrayOutputStream().also { out.compress(Bitmap.CompressFormat.JPEG, 25, it) }.toByteArray()
        }
    }
}
