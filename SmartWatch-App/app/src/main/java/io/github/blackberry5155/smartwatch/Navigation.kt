package io.github.blackberry5155.smartwatch

import android.app.Notification
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.util.Base64

/** Nebenbei: Läuft am Handy Google Maps, zeigt die Uhr auch dessen Hinweise. Die eigene Navigation ([Navigator]) braucht das nicht und geht vor. */
object Navigation {
    /** Keine Navigation mehr. */
    val NONE = Protocol.line("nav", "instr" to "", "distance" to "", "eta" to "", "action" to "", "icon" to "")
    private const val SIZE = 64                  // wie NAV_ICON in der Firmware
    private val DISTANCE = Regex("^([\\d.,]+\\s?(?:km|m|mi|ft|yd))\\b[\\s·:–-]*", RegexOption.IGNORE_CASE)
    private val TIME = Regex("\\b\\d{1,2}:\\d{2}\\b(\\s?[ap]\\.?m\\.?)?", RegexOption.IGNORE_CASE)

    data class Step(val distance: String, val instruction: String, val eta: String, val action: String)

    fun parse(title: String, text: String, sub: String): Step {
        val distance = DISTANCE.find(title)
        val rest = if (distance != null) title.substring(distance.range.last + 1).trim() else title
        val eta = (TIME.find(sub) ?: TIME.find(text))?.value ?: ""
        val instruction = listOf(rest, text.takeUnless { TIME.containsMatchIn(it) } ?: "").filter { it.isNotBlank() }.distinct().joinToString(", ")
        val low = instruction.lowercase()
        val action = when {
            "wenden" in low || "u-turn" in low -> "uturn_left"
            "links" in low || Regex("\\bleft\\b") in low -> if ("halb" in low || "leicht" in low || "slight" in low) "left_slight" else "left"
            "rechts" in low || Regex("\\bright\\b") in low -> if ("halb" in low || "leicht" in low || "slight" in low) "right_slight" else "right"
            else -> "continue"
        }
        return Step(distance?.groupValues?.get(1) ?: "", instruction, eta, action)
    }

    fun line(context: Context, n: Notification): String {
        fun extra(key: String) = Protocol.watchText(n.extras.getCharSequence(key))
        val step = parse(extra(Notification.EXTRA_TITLE), extra(Notification.EXTRA_TEXT), extra(Notification.EXTRA_SUB_TEXT))
        val icon = runCatching { n.getLargeIcon()?.loadDrawable(context) }.getOrNull()?.let {
            val b = Bitmap.createBitmap(SIZE, SIZE, Bitmap.Config.ARGB_8888)
            it.setBounds(0, 0, SIZE, SIZE)
            it.draw(Canvas(b))
            Base64.encodeToString(mask(b), Base64.NO_WRAP)
        } ?: ""
        return Protocol.line("nav", "instr" to Protocol.fit(step.instruction, 400), "distance" to step.distance, "eta" to step.eta,
            "action" to step.action, "icon" to icon)
    }

    /** Pfeil als 1 Bit pro Punkt. Ist der Hintergrund gefüllt, zählt der Unterschied zur Farbe am Rand. */
    fun mask(b: Bitmap): ByteArray {
        val out = ByteArray(SIZE * SIZE / 8)
        val edge = b.getPixel(SIZE / 2, 1)
        val filled = Color.alpha(edge) > 128
        for (y in 0 until SIZE) for (x in 0 until SIZE) {
            val p = b.getPixel(x, y)
            val difference = maxOf(kotlin.math.abs(Color.red(p) - Color.red(edge)), kotlin.math.abs(Color.green(p) - Color.green(edge)),
                kotlin.math.abs(Color.blue(p) - Color.blue(edge)))
            val on = Color.alpha(p) > 128 && (!filled || difference > 90)
            if (on) out[y * SIZE / 8 + x / 8] = (out[y * SIZE / 8 + x / 8].toInt() or (0x80 shr x % 8)).toByte()
        }
        return out
    }
}
