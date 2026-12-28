package io.github.blackberry5155.smartwatch

import android.content.Context
import android.graphics.*
import android.net.Uri
import java.io.File
import java.security.MessageDigest

/** Hintergrundbilder: ein paar gezeichnete und eigene Fotos. Alle haben genau die Grösse des Displays der Uhr. */
class Pictures(private val context: Context) {
    private val folder get() = File(context.filesDir, "bilder").apply { mkdirs() }
    private fun file(id: String) = File(folder, "$id.png")

    /** Eigene Bilder, das neuste zuerst. */
    fun own(): List<String> = folder.listFiles().orEmpty().filter { it.extension == "png" && ID.matches(it.nameWithoutExtension) }
        .sortedByDescending { it.lastModified() }.map { it.nameWithoutExtension }
    fun all(): List<String> = own() + DESIGNS.keys

    fun bitmap(id: String): Bitmap? = DESIGNS[id]?.let { draw -> Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.ARGB_8888).also { draw(Canvas(it)) } }
        ?: if (ID.matches(id)) BitmapFactory.decodeFile(file(id).path) else null

    /** So, wie die Uhr das Bild speichert. */
    fun pixels(id: String) = raw(bitmap(id) ?: throw Problem("Das Bild gibt es nicht mehr."))

    fun open(uri: Uri): Bitmap = try {
        ImageDecoder.decodeBitmap(ImageDecoder.createSource(context.contentResolver, uri)) { decoder, info, _ ->
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            decoder.setTargetSampleSize(maxOf(1, maxOf(info.size.width, info.size.height) / 2048))
        }
    } catch (e: Exception) { throw Problem("Dieses Bild lässt sich nicht öffnen.") }

    /** Speichert den Ausschnitt [area] aus [photo] (in Bildpunkten) und liefert den Namen. */
    fun add(photo: Bitmap, area: RectF): String {
        val out = Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.ARGB_8888)
        Canvas(out).apply {
            drawColor(Color.BLACK)                // für durchsichtige Bilder
            val m = Matrix().apply { setRectToRect(area, RectF(0f, 0f, WIDTH.toFloat(), HEIGHT.toFloat()), Matrix.ScaleToFit.FILL) }
            drawBitmap(photo, m, Paint(Paint.FILTER_BITMAP_FLAG))
        }
        val id = name(out)
        keep(id) { out.compress(Bitmap.CompressFormat.PNG, 100, it) }
        return id
    }
    private fun keep(id: String, write: (java.io.OutputStream) -> Unit) {
        val temp = File(folder, "neu")
        temp.outputStream().use(write)
        if (!temp.renameTo(file(id))) throw Problem("Das Bild liess sich nicht speichern.")
        own().drop(MAX_OWN).forEach(::remove)
    }
    /** Für die Sicherung. */
    fun png(id: String): ByteArray? = if (ID.matches(id)) file(id).takeIf { it.exists() }?.readBytes() else null
    fun put(id: String, png: ByteArray) { if (ID.matches(id) && id !in own()) keep(id) { it.write(png) } }
    fun remove(id: String) { if (ID.matches(id)) file(id).delete() }

    companion object {
        const val WIDTH = 410
        const val HEIGHT = 502
        const val MAX_OWN = 24
        private val ID = Regex("[0-9a-f]{8}")
        /** Gleiches Bild, gleicher Name. */
        fun name(b: Bitmap) = MessageDigest.getInstance("SHA-256").digest(raw(b)).take(4).joinToString("") { "%02x".format(it) }
        private val BAYER = intArrayOf(0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)

        /** RGB565, höheres Byte zuerst. Das Raster verhindert Streifen in Farbverläufen. */
        fun raw(b: Bitmap): ByteArray {
            val p = IntArray(WIDTH * HEIGHT)
            b.getPixels(p, 0, WIDTH, 0, 0, WIDTH, HEIGHT)
            val out = ByteArray(p.size * 2)
            for (i in p.indices) {
                val t = BAYER[(i / WIDTH and 3) * 4 + (i % WIDTH and 3)]      // 0..15
                fun level(value: Int, max: Int) = (value * max * 16 + t * 255) / (255 * 16)
                val c = level(p[i] shr 16 and 255, 31) shl 11 or (level(p[i] shr 8 and 255, 63) shl 5) or level(p[i] and 255, 31)
                out[i * 2] = (c shr 8).toByte()
                out[i * 2 + 1] = c.toByte()
            }
            return out
        }

        private const val W = WIDTH.toFloat()
        private const val H = HEIGHT.toFloat()
        private fun paint(color: Long) = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color.toInt() }
        private fun Canvas.sky(vararg colors: Long) =
            drawRect(0f, 0f, W, H, Paint().apply { shader = LinearGradient(0f, 0f, 0f, H, colors.map(Long::toInt).toIntArray(), null, Shader.TileMode.CLAMP) })
        private fun Canvas.glow(x: Float, y: Float, r: Float, color: Long) =
            drawCircle(x, y, r, Paint().apply { shader = RadialGradient(x, y, r, color.toInt(), color.toInt() and 0xFFFFFF, Shader.TileMode.CLAMP) })
        private fun Canvas.hill(color: Long, vararg heights: Float) = drawPath(Path().apply {
            moveTo(0f, H); lineTo(0f, heights[0])
            val step = W / (heights.size - 1)
            for (i in 1 until heights.size) cubicTo(step * (i - 0.5f), heights[i - 1], step * (i - 0.5f), heights[i], step * i, heights[i])
            lineTo(W, H); close()
        }, paint(color))

        /** Fest eingebaut. Wer eine Zeichnung ändert, gibt ihr einen neuen Namen: Die Uhr behält Bilder unter diesem Namen. */
        val DESIGNS: Map<String, (Canvas) -> Unit> = linkedMapOf(
            "d0000001" to { c ->                  // Abendrot
                c.sky(0xFF1B1238, 0xFF5B2263, 0xFFD2525A, 0xFFF7A35C)
                c.glow(205f, 330f, 170f, 0xFFFFD08A); c.drawCircle(205f, 330f, 52f, paint(0xFFFFE3B0))
                c.hill(0xFF5A2350, 380f, 340f, 390f, 350f); c.hill(0xFF33163B, 420f, 440f, 395f, 430f); c.hill(0xFF170B20, 470f, 440f, 465f, 450f)
            },
            "d0000002" to { c ->                  // Berge bei Nacht
                c.sky(0xFF050B1E, 0xFF0D2347, 0xFF23508A)
                val r = java.util.Random(7)
                repeat(90) { c.drawCircle(r.nextFloat() * W, r.nextFloat() * 300f, 0.6f + r.nextFloat() * 1.4f, paint(0xB0FFFFFF)) }
                c.glow(300f, 100f, 90f, 0x80CFE2FF); c.drawCircle(300f, 100f, 26f, paint(0xFFF1F5FF))
                fun peaks(color: Long, vararg p: Float) = c.drawPath(Path().apply { moveTo(0f, H); for (i in p.indices step 2) lineTo(p[i], p[i + 1]); lineTo(W, H); close() }, paint(color))
                peaks(0xFF1B3B66, 0f, 340f, 90f, 260f, 160f, 330f, 250f, 230f, 340f, 320f, 410f, 280f)
                peaks(0xFFE6EEFA, 228f, 254f, 250f, 230f, 274f, 254f, 258f, 262f, 246f, 252f, 236f, 264f)
                c.drawRect(0f, 330f, W, H, paint(0xFF1B3B66))
                peaks(0xFF0B1C36, 0f, 420f, 70f, 350f, 150f, 420f, 210f, 370f, 300f, 430f, 370f, 360f, 410f, 390f)
            },
            "d0000003" to { c ->                  // Nordlicht
                c.sky(0xFF020812, 0xFF061A2B, 0xFF04101C)
                c.save(); c.rotate(-18f, 205f, 200f)
                for ((x, y, color) in listOf(Triple(90f, 220f, 0x7018E0A0L), Triple(210f, 170f, 0x8020D8C0L), Triple(330f, 230f, 0x607A5CFFL))) { c.save(); c.scale(0.55f, 1.6f, x, y); c.glow(x, y, 170f, color); c.restore() }
                c.restore()
                c.hill(0xFF01060C, 430f, 400f, 440f, 410f, 430f)
            },
            "d0000004" to { c ->                  // Meer
                c.sky(0xFF04263A, 0xFF07506B, 0xFF0B8F9C)
                c.hill(0xFF0A7C8C, 210f, 180f, 220f, 190f); c.hill(0xFF08647A, 290f, 310f, 270f, 300f); c.hill(0xFF064A63, 370f, 345f, 385f, 360f); c.hill(0xFF04304A, 440f, 455f, 425f, 450f)
            },
            "d0000005" to { c ->                  // Farbwolken
                c.drawColor(0xFF12081F.toInt())
                c.glow(60f, 90f, 260f, 0xD0E0347A); c.glow(370f, 180f, 260f, 0xC0355CFF); c.glow(130f, 440f, 280f, 0xC0FF8A30); c.glow(380f, 470f, 200f, 0xB018C8B0)
            },
            "d0000006" to { c ->                  // Karbon
                c.drawColor(0xFF101113.toInt())
                val a = paint(0xFF1E2023); val b = paint(0xFF292C30)
                for (y in 0..HEIGHT / 12) for (x in 0..WIDTH / 12) c.drawRoundRect(x * 12 + 1f, y * 12 + 1f, x * 12 + 11f, y * 12 + 11f, 3f, 3f, if ((x + y) % 2 == 0) a else b)
                c.glow(205f, 120f, 300f, 0x28FFFFFF)
            }
        )
    }
}
