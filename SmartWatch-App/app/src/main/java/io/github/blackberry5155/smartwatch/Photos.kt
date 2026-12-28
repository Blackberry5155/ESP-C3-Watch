package io.github.blackberry5155.smartwatch

import android.content.Context
import android.graphics.*
import android.net.Uri
import kotlinx.coroutines.*
import java.io.ByteArrayOutputStream

/**
 * Fotos aus Mitteilungen. Android erlaubt den Zugriff nur, solange die Mitteilung da ist, darum liegt gleich eine kleine
 * Fassung bereit: nur im Arbeitsspeicher und nur die neusten. Zur Uhr geht sie erst, wenn man das Foto dort antippt.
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
                val jpeg = withContext(Dispatchers.IO) { source()?.let(::small) } ?: return@launch
                kept[id] = jpeg
                if (kept.size > MAX) kept.remove(kept.keys.first())
                ready()
            } catch (e: CancellationException) { throw e
            } catch (e: Throwable) { Log.add("Foto: ${e.javaClass.simpleName}")      // auch zu wenig Speicher
            } finally { loading -= id }
        }
    }

    /** Die Uhr hat es geöffnet. */
    fun show(id: Long) {
        val jpeg = kept[id] ?: return send(Protocol.line("photo", "p" to id, "msg" to "Das Foto ist nicht mehr da. Am Handy kannst du es ansehen."))
        val before = job
        job = scope.launch {
            before?.cancelAndJoin()              // an der Uhr ist nur eines offen
            try { deliver(id, jpeg) } catch (e: CancellationException) { throw e } catch (e: Exception) {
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
            val (w, h) = fit(info.size.width, info.size.height)
            decoder.setTargetSize(w, h)
        }
    }

    companion object {
        const val WIDTH = 362                    // gleich in files.cpp
        const val HEIGHT = 400
        private const val MAX = 40

        fun fit(w: Int, h: Int): Pair<Int, Int> {
            val scale = minOf(1f, WIDTH.toFloat() / w, HEIGHT.toFloat() / h)
            return maxOf(8, (w * scale).toInt()) to maxOf(8, (h * scale).toInt())
        }
        /** JPEG für die Uhr. */
        fun small(photo: Bitmap): ByteArray {
            val (w, h) = fit(photo.width, photo.height)
            val out = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            val soft = if (photo.config == Bitmap.Config.HARDWARE) photo.copy(Bitmap.Config.ARGB_8888, false) else photo
            Canvas(out).apply {
                drawColor(Color.BLACK)           // für durchsichtige Sticker
                drawBitmap(soft, null, Rect(0, 0, w, h), Paint(Paint.FILTER_BITMAP_FLAG))
            }
            return ByteArrayOutputStream().also { out.compress(Bitmap.CompressFormat.JPEG, 85, it) }.toByteArray()
        }
    }
}
