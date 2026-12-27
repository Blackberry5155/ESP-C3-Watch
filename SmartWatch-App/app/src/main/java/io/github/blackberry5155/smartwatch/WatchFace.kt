package io.github.blackberry5155.smartwatch

import android.graphics.*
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

    fun draw(c: Canvas, picture: Bitmap?) {
        c.drawColor(Color.BLACK)
        if (picture != null) {
            c.drawBitmap(picture, null, RectF(0f, 0f, 410f, 502f), Paint(Paint.FILTER_BITMAP_FLAG))
            c.drawRect(0f, 0f, 410f, 502f, solid(0, look.dim * 255 / 100))
        }
        val time = "%02d:%02d".format(if (look.hour24) now.hour else (now.hour + 11) % 12 + 1, now.minute)
        val side = if (!look.hour24) (if (now.hour < 12) "AM" else "PM") else if (look.seconds) "%02d".format(now.second) else ""
        val day = listOf("Mo", "Di", "Mi", "Do", "Fr", "Sa", "So")[now.dayOfWeek.value - 1] + " %02d.%02d".format(now.dayOfMonth, now.monthValue)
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
                val glass = if (picture != null) 153 else 255
                val inside = Color.rgb((look.text shr 16 and 255) * 17 / 100, (look.text shr 8 and 255) * 17 / 100, (look.text and 255) * 17 / 100)
                c.plate(402f, 494f, 96f, 0f, 0f, 0, 0x2A2A2E, 6f, 0)
                if (look.steps) { c.plate(250f, 36f, 18f, 0f, -222f, 0x141416, look.rings, 2f, glass); c.text("Schritte $steps/${look.goal}", 0f, -222f, 20f, look.text) }
                if (look.weather) { c.plate(260f, 34f, 17f, 0f, 222f, 0x141416, look.rings, 2f, glass); c.text(WEATHER, 0f, 222f, 20f, look.text) }
                c.plate(372f, 372f, 186f, 0f, 0f, 0x0C0C0E, 0x3A3A40, 4f, if (picture != null) 0 else 255)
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
    private companion object { const val WEATHER = "7°C bewölkt" }
}
