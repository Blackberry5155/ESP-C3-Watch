package io.github.blackberry5155.smartwatch

import android.graphics.*
import android.text.TextPaint
import android.text.TextUtils
import android.util.SizeF
import java.time.LocalDateTime
import kotlin.math.cos
import kotlin.math.sin

/** Zeichnet das Zifferblatt so, wie es die Uhr macht (buildClock in ui.cpp). Koordinaten: 410 x 502. */
class WatchFace(private val look: Look, private val now: LocalDateTime, private val steps: Int, private val battery: Int) {
    private val cx = 205f
    private val cy = 251f
    private fun solid(rgb: Int, alpha: Int = 255) = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(alpha, rgb shr 16 and 255, rgb shr 8 and 255, rgb and 255) }
    private fun stroke(rgb: Int, width: Float) = solid(rgb).apply { style = Paint.Style.STROKE; strokeWidth = width; strokeCap = Paint.Cap.ROUND }
    private fun at(turn: Double, r: Float) = PointF(cx + r * sin(turn * 2 * Math.PI).toFloat(), cy - r * cos(turn * 2 * Math.PI).toFloat())

    private fun Canvas.text(s: String, dx: Float, dy: Float, size: Float, rgb: Int) {
        val p = solid(rgb).apply { textSize = size; textAlign = Paint.Align.CENTER; typeface = Typeface.create(Typeface.SANS_SERIF, 500, false) }
        drawText(s, cx + dx, cy + dy - (p.ascent() + p.descent()) / 2, p)
    }
    private fun Canvas.plate(w: Float, h: Float, r: Float, dx: Float, dy: Float, fill: Int, border: Int, width: Float, alpha: Int) {
        val box = RectF(cx + dx - w / 2, cy + dy - h / 2, cx + dx + w / 2, cy + dy + h / 2)
        drawRoundRect(box, r, r, solid(fill, alpha))
        box.inset(width / 2, width / 2)
        drawRoundRect(box, r - width / 2, r - width / 2, stroke(border, width))
    }
    private fun Canvas.ring(dx: Float, r: Float, width: Float, part: Float) {
        val box = RectF(cx + dx - r, cy - r, cx + dx + r, cy + r).apply { inset(width / 2, width / 2) }
        drawArc(box, 0f, 360f, false, stroke(0x26262A, width))
        if (part > 0) drawArc(box, -90f, 360 * part.coerceAtMost(1f), false, stroke(look.rings, width))
    }
    private fun Canvas.hand(turn: Double, from: Float, to: Float, width: Float, rgb: Int) {
        val a = at(turn, from); val b = at(turn, to)
        drawLine(a.x, a.y, b.x, b.y, stroke(rgb, width))
    }
    private fun Canvas.hands(hour: Float, minute: Float, second: Float, core: Boolean) {
        val h = (now.hour % 12 + now.minute / 60.0) / 12
        val m = (now.minute + now.second / 60.0) / 60
        hand(h, 0f, 105f, hour, look.hands); hand(m, 0f, 148f, minute, look.hands)
        if (core) { hand(h, 45f, 98f, 4f, 0xFFFFFF); hand(m, 45f, 141f, 3f, 0xFFFFFF) }
        if (look.seconds && !look.saver) hand(now.second / 60.0, 0f, 165f, second, look.hands)
    }
    private fun Canvas.ticks(minutes: Boolean, inner: Float, width: Float) {
        for (i in 0 until 60) {
            val hour = i % 5 == 0
            if (if (minutes) i % 30 == 0 else !hour) continue
            hand(i / 60.0, if (hour) inner else 172f, 178f, if (hour) width else 2f, if (hour) 0xF0F0F0 else 0x8A8A90)
        }
    }
    private fun Canvas.counts(dy: Float) {
        val both = look.battery && look.messages
        if (look.battery) text("$battery%", if (both) -52f else 0f, dy, 28f, look.text)
        if (look.messages) { envelope(if (both) 40f else -18f, dy); text("2", if (both) 72f else 18f, dy, 28f, look.text) }
    }
    private fun Canvas.envelope(dx: Float, dy: Float) {
        val x = cx + dx; val y = cy + dy
        drawRoundRect(x - 10, y - 7, x + 10, y + 7, 2f, 2f, solid(0xAAAAAA))
        drawPath(Path().apply { moveTo(x - 9, y - 5); lineTo(x, y + 1); lineTo(x + 9, y - 5) }, stroke(0x202022, 1.6f))
    }

    // ---------- Zifferblätter aus Elementen (face.cpp) ----------
    private fun textSize(i: FaceLayout.Item) = (if (i.kind in "TUVS") TIME else TEXT)[i.size]
    private fun ink(i: FaceLayout.Item) = TextPaint(solid(i.rgb(look))).apply { textSize = textSize(i); textAlign = Paint.Align.CENTER; typeface = Typeface.create(Typeface.SANS_SERIF, 500, false) }
    private fun words(i: FaceLayout.Item): String = when (i.kind) {
        'T' -> "%02d:%02d".format(hour(), now.minute); 'U' -> "%02d".format(hour()); 'V' -> "%02d".format(now.minute); 'S' -> "%02d".format(now.second)
        'D' -> day(); 'P' -> "$steps Schritte"; 'B' -> "$battery%"; 'M' -> "2"; 'W' -> WEATHER; 'E' -> "14:30 Zahnarzt"; 'A' -> nextAlarm(look.alarms, now) ?: "Kein Wecker"
        else -> ""
    }
    private fun icon(i: FaceLayout.Item) = if (i.kind == 'M' || i.kind == 'A' && nextAlarm(look.alarms, now) != null) textSize(i) * 1.15f else 0f
    /** Breite und Höhe eines Elements, zum Anfassen im Editor. */
    fun extent(i: FaceLayout.Item): SizeF = when (i.kind) {
        'H' -> (HAND[i.size] * 2).let { SizeF(it, it) }
        'I' -> (HAND[i.size] * 2 + 12).let { SizeF(it, it) }
        'R', 'C' -> SizeF(RING[i.size], RING[i.size])
        else -> SizeF(minOf(ink(i).measureText(words(i)) + icon(i), room(i)), textSize(i) * 1.1f)
    }
    private fun room(i: FaceLayout.Item) = if (i.kind in "WEA") (2 * minOf(i.x, 410 - i.x) - 20).coerceIn(80, 340).toFloat() else 2000f
    private fun Canvas.item(i: FaceLayout.Item) {
        val x = i.x.toFloat(); val y = i.y.toFloat(); val rgb = i.rgb(look)
        fun line(turn: Double, from: Float, to: Float, width: Float) {
            val s = sin(turn * 2 * Math.PI).toFloat(); val c = cos(turn * 2 * Math.PI).toFloat()
            drawLine(x + from * s, y - from * c, x + to * s, y - to * c, stroke(rgb, width))
        }
        when (i.kind) {
            'H' -> {
                val r = HAND[i.size]; val w = WIDTHS[i.size]
                line((now.hour % 12 + now.minute / 60.0) / 12, 0f, r * 0.6f, w[0]); line((now.minute + now.second / 60.0) / 60, 0f, r * 0.86f, w[1])
                if (look.seconds && !look.saver) line(now.second / 60.0, 0f, r * 0.95f, w[2])
                drawCircle(x, y, 3f + 2 * i.size, solid(rgb))
            }
            'I' -> for (n in 0 until 12) { val r = HAND[i.size] + 6; line(n / 12.0, r - (if (n % 3 == 0) 9 else 5) * i.size, r, 1f + i.size) }
            'R', 'C' -> {
                val width = 4f + 2 * i.size; val r = RING[i.size] / 2 - width / 2
                val box = RectF(x - r, y - r, x + r, y + r)
                drawArc(box, 0f, 360f, false, stroke(0x26262A, width))
                val part = if (i.kind == 'R') steps.toFloat() / maxOf(look.goal, 1) else battery / 100f
                if (part > 0) drawArc(box, -90f, 360 * part.coerceAtMost(1f), false, stroke(rgb, width))
            }
            else -> {
                val p = ink(i); val gap = icon(i); val size = textSize(i)
                val text = TextUtils.ellipsize(words(i), p, room(i) - gap, TextUtils.TruncateAt.END).toString()
                val left = x - (p.measureText(text) + gap) / 2
                p.textAlign = Paint.Align.LEFT
                drawText(text, left + gap, y - (p.ascent() + p.descent()) / 2, p)
                if (gap == 0f) return
                val h = size * 0.36f; val m = left + size * 0.45f
                if (i.kind == 'M') {
                    drawRoundRect(m - size * 0.45f, y - h, m + size * 0.45f, y + h, size * 0.1f, size * 0.1f, p)
                    drawPath(Path().apply { moveTo(m - size * 0.4f, y - h * 0.6f); lineTo(m, y + h * 0.15f); lineTo(m + size * 0.4f, y - h * 0.6f) }, stroke(0x202022, size * 0.07f))
                } else {
                    drawPath(Path().apply {
                        moveTo(m - size * 0.4f, y + h * 0.7f); cubicTo(m - size * 0.2f, y + h * 0.3f, m - size * 0.36f, y - h, m, y - h)
                        cubicTo(m + size * 0.36f, y - h, m + size * 0.2f, y + h * 0.3f, m + size * 0.4f, y + h * 0.7f); close()
                    }, p)
                    drawCircle(m, y + h * 0.95f, size * 0.09f, p)
                }
            }
        }
    }
    private fun hour() = if (look.hour24) now.hour else (now.hour + 11) % 12 + 1
    private fun day() = DAYS[now.dayOfWeek.value - 1] + " %02d.%02d".format(now.dayOfMonth, now.monthValue)

    fun draw(c: Canvas, picture: Bitmap?) {
        c.drawColor(Color.BLACK)
        if (picture != null) c.drawBitmap(picture, null, RectF(0f, 0f, 410f, 502f), Paint(Paint.FILTER_BITMAP_FLAG))
        over(c, picture != null)
    }
    /** Das Zifferblatt über einem schon gezeichneten Hintergrund. */
    fun over(c: Canvas, picture: Boolean) {
        if (picture) c.drawRect(0f, 0f, 410f, 502f, solid(0, look.dim * 255 / 100))
        look.layout?.let { layout -> layout.items.forEach { c.item(it) }; return }
        val time = "%02d:%02d".format(hour(), now.minute)
        val side = if (!look.hour24) (if (now.hour < 12) "AM" else "PM") else if (look.seconds) "%02d".format(now.second) else ""
        val day = day()
        val part = steps.toFloat() / look.goal
        when (look.face) {
            Look.DIGITAL -> {
                if (look.date) c.text(day, 0f, -138f, 28f, look.text)
                c.text(time, 0f, -50f, 110f, look.hands)
                c.text(side, 0f, 30f, 28f, look.text)
                if (look.steps) {
                    c.text("Schritte $steps/${look.goal}", 0f, 78f, 20f, look.text)
                    c.drawRoundRect(cx - 135, cy + 99, cx + 135, cy + 109, 5f, 5f, solid(0x3A3A40))
                    c.drawRoundRect(cx - 135, cy + 99, cx - 135 + 270 * part.coerceAtMost(1f), cy + 109, 5f, 5f, solid(look.rings))
                }
                c.counts(150f)
                if (look.weather) c.text(WEATHER, 0f, 200f, 20f, look.text)
            }
            Look.SIMPLE -> {
                if (look.steps) c.ring(0f, 194f, 4f, part)
                c.ticks(false, 164f, 4f)
                if (look.digital) c.text(time, 0f, -84f, 28f, look.text)
                if (look.date) c.text(day, 0f, 70f, 28f, look.text)
                c.counts(112f)
                if (look.weather) c.text(WEATHER, 0f, 222f, 20f, look.text)
                c.hands(9f, 7f, 2f, false)
                c.drawCircle(cx, cy, 8f, solid(look.hands))
            }
            else -> {
                val glass = if (picture) 153 else 255
                val inside = Color.rgb((look.text shr 16 and 255) * 17 / 100, (look.text shr 8 and 255) * 17 / 100, (look.text and 255) * 17 / 100)
                c.plate(402f, 494f, 96f, 0f, 0f, 0, 0x2A2A2E, 6f, 0)
                if (look.steps) { c.plate(250f, 36f, 18f, 0f, -222f, 0x141416, look.rings, 2f, glass); c.text("Schritte $steps/${look.goal}", 0f, -222f, 20f, look.text) }
                if (look.weather) { c.plate(260f, 34f, 17f, 0f, 222f, 0x141416, look.rings, 2f, glass); c.text(WEATHER, 0f, 222f, 20f, look.text) }
                c.plate(372f, 372f, 186f, 0f, 0f, 0x0C0C0E, 0x3A3A40, 4f, if (picture) 0 else 255)
                if (look.steps) c.ring(0f, 194f, 7f, part)
                c.ticks(true, 160f, 7f)
                c.text("12", 0f, -158f, 28f, 0xFFFFFF); c.text("6", 0f, 158f, 28f, 0xFFFFFF)
                if (look.date) { c.plate(170f, 46f, 12f, 0f, -98f, inside, 0x3A3A40, 2f, glass); c.text(day, 0f, -98f, 28f, look.text) }
                if (look.battery) { c.ring(-104f, 44f, 8f, battery / 100f); c.text("$battery%", -104f, 0f, 20f, look.text) }
                if (look.messages) { c.plate(88f, 88f, 44f, 104f, 0f, inside, look.rings, 4f, glass); c.text("2", 104f, -8f, 28f, look.text); c.envelope(104f, 22f) }
                if (look.digital) {
                    c.plate(250f, 70f, 14f, 0f, 90f, inside, 0x3A3A40, 2f, glass)
                    c.text(time, if (side.isEmpty()) 0f else -22f, 90f, 56f, look.text); c.text(side, 96f, 98f, 28f, look.text)
                }
                c.hands(14f, 11f, 3f, true)
                c.drawCircle(cx, cy, 8f, stroke(look.hands, 6f)); c.drawCircle(cx, cy, 5f, solid(0))
            }
        }
    }
    companion object {
        private const val WEATHER = "7°C bewölkt"
        private val DAYS = listOf("Mo", "Di", "Mi", "Do", "Fr", "Sa", "So")
        private val TEXT = floatArrayOf(0f, 20f, 28f, 44f)
        private val TIME = floatArrayOf(0f, 28f, 56f, 110f)
        private val HAND = floatArrayOf(0f, 60f, 110f, 172f)
        private val RING = floatArrayOf(0f, 90f, 190f, 388f)
        private val WIDTHS = arrayOf(floatArrayOf(), floatArrayOf(6f, 4f, 2f), floatArrayOf(8f, 6f, 2f), floatArrayOf(11f, 8f, 3f))

        /** "07:00", an einem anderen Tag "Di 07:00"; null: kein Wecker an. */
        fun nextAlarm(all: List<WakeTime>, now: LocalDateTime): String? = all.filter { it.on }.mapNotNull { a ->
            (0L..7L).map { now.toLocalDate().plusDays(it).atStartOfDay().plusMinutes(a.minutes.toLong()) }
                .firstOrNull { it > now && (a.days == 0 || a.days shr (it.dayOfWeek.value - 1) and 1 == 1) }
        }.minOrNull()?.let { (if (it.toLocalDate() == now.toLocalDate()) "" else DAYS[it.dayOfWeek.value - 1] + " ") + "%02d:%02d".format(it.hour, it.minute) }
    }
}
