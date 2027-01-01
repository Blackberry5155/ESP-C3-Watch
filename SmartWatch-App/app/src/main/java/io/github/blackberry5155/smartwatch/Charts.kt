package io.github.blackberry5155.smartwatch

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.input.pointer.PointerInputScope
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.*
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.ZonedDateTime
import java.time.format.DateTimeFormatter
import java.time.format.TextStyle
import java.util.Locale
import kotlin.math.abs
import kotlin.math.ceil

internal fun thousands(n: Int) = "%,d".format(Locale.GERMAN, n)
private fun axis(n: Int) = if (n >= 1000 && n % 1000 == 0) "${n / 1000}k" else if (n >= 1000) "%.1fk".format(Locale.GERMAN, n / 1000f) else "$n"

/** Antippen oder waagrecht ziehen zeigt einen Wert, senkrecht scrollt weiter die Seite. */
private fun Modifier.scrub(key: Any?, at: PointerInputScope.(Float) -> Unit) = pointerInput(key) {
    val scope = this
    awaitEachGesture {
        val down = awaitFirstDown(requireUnconsumed = false)
        var mine = false
        while (true) {
            val e = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
            val d = e.position - down.position
            if (e.isConsumed && !mine) break                              // die Seite scrollt
            if (!e.pressed) { if (!mine) scope.at(e.position.x); break }
            if (!mine && abs(d.x) > viewConfiguration.touchSlop && abs(d.x) > abs(d.y)) mine = true
            if (mine) { scope.at(e.position.x); e.consume() }
        }
    }
}
private fun DrawScope.words(m: TextMeasurer, text: String, style: androidx.compose.ui.text.TextStyle, x: Float, y: Float, centre: Boolean = true) {
    val t = m.measure(text, style, maxLines = 1, softWrap = false)
    val left = if (centre) (x - t.size.width / 2f).coerceIn(0f, maxOf(0f, size.width - t.size.width)) else x
    drawText(t, topLeft = Offset(left, y))
}

@Composable internal fun StepsCard(all: Map<String, Int>, goal: Int, today: LocalDate = LocalDate.now()) = Card {
    val colors = MaterialTheme.colorScheme
    var month by rememberSaveable { mutableStateOf(false) }
    var back by rememberSaveable { mutableIntStateOf(0) }
    val days = remember(all, month, back, today) { StepHistory.span(all, month, back, today) }
    var picked by rememberSaveable(month, back) { mutableIntStateOf(-1) }
    Title("Schritte")
    if (all.isEmpty()) return@Card Small("Kommen von der Uhr, sobald sie verbunden ist.")
    Row(Modifier.fillMaxWidth().selectableGroup(), Arrangement.spacedBy(8.dp)) {
        Box(Modifier.weight(1f)) { Choice("Woche", !month) { month = false; back = 0 } }
        Box(Modifier.weight(1f)) { Choice("Monat", month) { month = true; back = 0 } }
    }
    val first = days.first().date; val last = days.last().date
    val span = when {
        month -> first.month.getDisplayName(TextStyle.FULL, Locale.GERMAN) + if (first.year != today.year) " ${first.year}" else ""
        back == 0 -> "Diese Woche"; back == 1 -> "Letzte Woche"
        else -> "${first.format(SHORT)} bis ${last.format(if (last.year != today.year) LONG else SHORT)}"
    }
    val oldest = remember(all) { StepHistory.oldest(all) }
    Row(verticalAlignment = Alignment.CenterVertically) {
        val kind = if (month) "Monat" else "Woche"
        IconButton({ back++ }, Modifier.size(48.dp).semantics { contentDescription = "$kind davor" }, oldest != null && oldest < first) { Icon(painterResource(R.drawable.ic_back), null) }
        Text(span, Modifier.weight(1f).semantics { liveRegion = LiveRegionMode.Polite }, textAlign = androidx.compose.ui.text.style.TextAlign.Center, style = MaterialTheme.typography.labelLarge)
        IconButton({ back-- }, Modifier.size(48.dp).semantics { contentDescription = "$kind danach" }, back > 0) { Icon(painterResource(R.drawable.ic_next), null) }
    }
    val counted = days.mapNotNull { it.count }
    val day = days.getOrNull(picked)
    // Ohne Auswahl: heute oder der Durchschnitt des Zeitraums
    val shown = day ?: days.firstOrNull { it.date == today && !month }
    Column {
        Text(if (shown != null) shown.count?.let(::thousands) ?: "Keine Daten" else if (counted.isEmpty()) "Keine Daten" else thousands(counted.average().toInt()),
            style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.SemiBold)
        val average = if (counted.size > 1) "Durchschnitt ${thousands(counted.average().toInt())}" else null
        Small(when {
            shown == null -> if (counted.isEmpty()) "In diesem Zeitraum war die Uhr nicht verbunden." else "im Durchschnitt pro Tag, zusammen ${thousands(counted.sum())}"
            shown.date == today -> listOfNotNull("Heute", average).joinToString(", ")
            else -> listOfNotNull(shown.date.dayOfWeek.getDisplayName(TextStyle.FULL, Locale.GERMAN) + ", " + shown.date.format(SHORT), average).joinToString(", ")
        })
    }
    val measure = rememberTextMeasurer()
    val label = MaterialTheme.typography.labelSmall.copy(color = colors.onSurfaceVariant)
    val lineHeight = with(androidx.compose.ui.platform.LocalDensity.current) { measure.measure("0", label).size.height.toDp() }
    val most = maxOf(counted.maxOrNull() ?: 0, goal)
    val grown by growth(month, back)                                       // die Balken wachsen nacheinander
    val step = listOf(500, 1000, 2000, 2500, 5000, 10000, 20000, 50000).first { most / it <= 3 || it == 50000 }
    val top = ceil(most / step.toFloat()).toInt().coerceAtLeast(1) * step
    val text = "Schritte pro Tag, $span. " + if (month) "Durchschnitt ${counted.average().takeIf { !it.isNaN() }?.toInt() ?: 0}, höchstens ${counted.maxOrNull() ?: 0}." else
        days.filter { it.count != null }.joinToString { "${it.date.dayOfWeek.getDisplayName(TextStyle.FULL, Locale.GERMAN)} ${it.count}" }
    Canvas(Modifier.fillMaxWidth().height(150.dp + lineHeight).semantics { contentDescription = text }.scrub(days) { x ->
        picked = ((x - AXIS.dp.toPx() * fontScale.coerceIn(1f, 1.6f)) / ((size.width - AXIS.dp.toPx() * fontScale.coerceIn(1f, 1.6f)) / days.size)).toInt().coerceIn(0, days.lastIndex)
    }) {
        val left = AXIS.dp.toPx() * fontScale.coerceIn(1f, 1.6f); val base = size.height - lineHeight.toPx() - 6.dp.toPx(); val head = 8.dp.toPx()
        fun y(v: Float) = base - (base - head) * v / top
        for (v in 0..top step step) {
            drawLine(colors.outlineVariant, Offset(left, y(v.toFloat())), Offset(size.width, y(v.toFloat())), 1.dp.toPx())
            words(measure, axis(v), label, 0f, y(v.toFloat()) - lineHeight.toPx() / 2, false)
        }
        val slot = (size.width - left) / days.size
        val width = minOf(slot - 2.dp.toPx(), 24.dp.toPx())
        days.forEachIndexed { i, d ->
            val x = left + slot * (i + 0.5f)
            if (d.count != null && d.count > 0) {
                val late = 0.4f * i / days.size
                val h = maxOf((base - y(d.count.toFloat())) * ((grown - late) / 0.6f).coerceIn(0f, 1f), 2.dp.toPx())
                val r = CornerRadius(minOf(4.dp.toPx(), width / 2, h))
                val active = if (day != null) d == day else true
                drawPath(Path().apply { addRoundRect(RoundRect(Rect(Offset(x - width / 2, base - h), Size(width, h)), topLeft = r, topRight = r)) }, colors.primary, if (active) 1f else 0.4f)
            }
            val name = if (!month) d.date.dayOfWeek.getDisplayName(TextStyle.SHORT, Locale.GERMAN).trimEnd('.') else if (d.date.dayOfMonth % 7 == 1) "${d.date.dayOfMonth}." else null
            if (name != null) words(measure, name, label.copy(color = if (d.date == today) colors.onSurface else colors.onSurfaceVariant), x, base + 4.dp.toPx())
        }
        // Das Ziel als feine Linie über den Balken
        drawLine(colors.onSurfaceVariant, Offset(left, y(goal.toFloat())), Offset(size.width, y(goal.toFloat())), 1.dp.toPx(), pathEffect = androidx.compose.ui.graphics.PathEffect.dashPathEffect(floatArrayOf(4.dp.toPx(), 4.dp.toPx())))
    }
    Small("Gestrichelt: dein Ziel, ${thousands(goal)} Schritte")
}
/** Platz links für die Zahlen der Achse; wächst mit der Schrift. */
private const val AXIS = 34
private val SHORT = DateTimeFormatter.ofPattern("d. MMM", Locale.GERMAN)
private val LONG = DateTimeFormatter.ofPattern("d. MMM yyyy", Locale.GERMAN)

@Composable internal fun BatteryCard(all: List<Charge>, now: ZonedDateTime = ZonedDateTime.now()) = Card {
    val colors = MaterialTheme.colorScheme
    var range by rememberSaveable { mutableIntStateOf(0) }
    val hours = if (range == 0) 48L else 7 * 24L
    val end = now.toEpochSecond() / 60; val start = end - hours * 60
    val part = remember(all, range, end) { all.filter { it.minute in start..end } }
    var picked by remember(part) { mutableStateOf<Charge?>(null) }
    Title("Akku der Uhr")
    if (all.isEmpty()) return@Card Small("Die Uhr misst den Akku laufend, auch im Schlaf. Die Kurve erscheint nach der ersten Verbindung mit Firmware ${Look.FIRMWARE}.")
    Row(Modifier.fillMaxWidth().selectableGroup(), Arrangement.spacedBy(8.dp)) {
        listOf("2 Tage", "7 Tage").forEachIndexed { i, name -> Box(Modifier.weight(1f)) { Choice(name, range == i) { range = i } } }
    }
    val zone = now.zone
    fun time(c: Charge) = Instant.ofEpochSecond(c.minute * 60).atZone(zone)
    val drain = remember(all) { BatteryLog.drain(all) }
    val last = picked ?: all.last()
    Column {
        Text("${last.percent} %", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.SemiBold)
        Small(when {
            picked != null -> time(last).format(DateTimeFormatter.ofPattern("EEEE, HH:mm", Locale.GERMAN)) + if (last.charging) ", lädt" else ""
            last.charging -> "Lädt"
            drain != null -> "Reicht noch etwa ${BatteryLog.duration(last.percent / drain)}, voll geladen etwa ${BatteryLog.duration(100 / drain)}"
            else -> "Wie lange er hält, steht hier nach ein paar Stunden ohne Ladegerät."
        })
    }
    val lasts = remember(all) { BatteryLog.endurance(all) }
    Row(Modifier.fillMaxWidth().semantics(mergeDescendants = true) {}, Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text("Von 80 % auf 20 %", style = MaterialTheme.typography.bodyLarge)
            Small(when {
                lasts == null -> "Steht hier, sobald der Akku in diesem Bereich um 10 % gesunken ist."
                lasts.measured -> "Gemessen, zuletzt am ${Instant.ofEpochSecond(lasts.minute * 60).atZone(zone).format(SHORT)}"
                else -> "Geschätzt aus ${lasts.from} % auf ${lasts.to} %"
            })
        }
        if (lasts != null) Text((if (lasts.measured) "" else "etwa ") + "${Math.round(lasts.hours)} Std.", style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.SemiBold)
    }
    val grown by growth(range)                                             // die Kurve zeichnet sich von links
    if (part.size < 2) return@Card Small("In diesem Zeitraum gibt es noch zu wenig Messungen.")
    val measure = rememberTextMeasurer()
    val label = MaterialTheme.typography.labelSmall.copy(color = colors.onSurfaceVariant)
    val lineHeight = with(androidx.compose.ui.platform.LocalDensity.current) { measure.measure("0", label).size.height.toDp() }
    Canvas(Modifier.fillMaxWidth().height(140.dp + lineHeight).semantics { contentDescription = "Akkuverlauf: von ${part.first().percent} auf ${part.last().percent} Prozent, tiefster Stand ${part.minOf { it.percent }} Prozent" }
        .scrub(part) { x ->
            val left = AXIS.dp.toPx() * fontScale.coerceIn(1f, 1.6f)
            val minute = start + (x - left) / (size.width - left) * (end - start)
            picked = part.minByOrNull { abs(it.minute - minute) }
        }) {
        val left = AXIS.dp.toPx() * fontScale.coerceIn(1f, 1.6f); val base = size.height - lineHeight.toPx() - 6.dp.toPx(); val head = 8.dp.toPx()
        fun x(m: Long) = left + (size.width - left) * (m - start) / (end - start)
        fun y(p: Int) = base - (base - head) * p / 100
        for (v in listOf(0, 50, 100)) {
            drawLine(colors.outlineVariant, Offset(left, y(v)), Offset(size.width, y(v)), 1.dp.toPx())
            words(measure, "$v", label, 0f, y(v) - lineHeight.toPx() / 2, false)
        }
        // Beschriftung an vollen Tagen, bei zwei Tagen auch mittags
        var t = Instant.ofEpochSecond(start * 60).atZone(zone).toLocalDate().atStartOfDay(zone)
        var free = left
        while (t.toEpochSecond() / 60 <= end) {
            val m = t.toEpochSecond() / 60
            if (m >= start) {
                drawLine(colors.outlineVariant, Offset(x(m), base), Offset(x(m), base + 4.dp.toPx()), 1.dp.toPx())
                val name = if (t.hour == 0) t.dayOfWeek.getDisplayName(TextStyle.SHORT, Locale.GERMAN).trimEnd('.') else "%02d:00".format(t.hour)
                val w = measure.measure(name, label).size.width
                if (x(m) - w / 2 >= free && x(m) + w / 2 <= size.width) { words(measure, name, label, x(m), base + 5.dp.toPx()); free = x(m) + w / 2 + 8.dp.toPx() }
            }
            t = if (range == 0) t.plusHours(12) else t.plusDays(1)
        }
        // Lücken (Uhr war aus) bleiben leer
        val line = Path(); val fill = Path()
        var before: Charge? = null
        fun close() { before?.let { fill.lineTo(x(it.minute), base); fill.close() } }
        for (c in part) {
            val b = before
            if (b == null || c.minute - b.minute > GAP) { close(); line.moveTo(x(c.minute), y(c.percent)); fill.moveTo(x(c.minute), base); fill.lineTo(x(c.minute), y(c.percent)) }
            else { line.lineTo(x(c.minute), y(c.percent)); fill.lineTo(x(c.minute), y(c.percent)) }
            before = c
        }
        close()
        clipRect(right = if (grown < 1f) left + (size.width - left) * grown else size.width + 9f) {
            drawPath(fill, colors.primary, 0.12f)
            drawPath(line, colors.primary, style = Stroke(2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))
        }
        if (grown < 1f) return@Canvas
        val p = picked ?: part.last()
        if (picked != null) drawLine(colors.onSurfaceVariant, Offset(x(p.minute), head), Offset(x(p.minute), base), 1.dp.toPx())
        drawCircle(colors.surfaceContainer, 6.dp.toPx(), Offset(x(p.minute), y(p.percent)))
        drawCircle(colors.primary, 4.dp.toPx(), Offset(x(p.minute), y(p.percent)))
    }
}
private const val GAP = 14 * 60L                                             // Minuten; im Tiefschlaf misst die Uhr nicht, eine Nacht soll keine Lücke geben
