package io.github.blackberry5155.smartwatch

import android.graphics.Bitmap
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.*
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import kotlin.math.abs
import kotlin.math.roundToInt

/** Ein Zifferblatt frei gestalten: Elemente antippen, mit dem Finger verschieben, Grösse und Farbe wählen. */
@Composable internal fun FaceEditor(start: FaceLayout, look: Look, background: Bitmap?, watch: WatchState, save: (FaceLayout) -> Unit, cancel: () -> Unit) {
    var text by rememberSaveable { mutableStateOf(start.text()) }
    val layout = remember(text) { FaceLayout.parse(text) ?: FaceLayout(start.name, emptyList()) }
    var chosen by rememberSaveable { mutableIntStateOf(0) }
    var naming by rememberSaveable { mutableStateOf(false) }
    var leaving by rememberSaveable { mutableStateOf(false) }
    var mixing by rememberSaveable { mutableStateOf(false) }
    fun set(items: List<FaceLayout.Item>) { text = layout.copy(items = items).text() }
    fun close() { if (text != start.text()) leaving = true else cancel() }
    val item = layout.items.getOrNull(chosen)
    fun edit(change: (FaceLayout.Item) -> FaceLayout.Item) = set(layout.items.mapIndexed { i, one -> if (i == chosen) change(one) else one })
    Dialog(::close, DialogProperties(usePlatformDefaultWidth = false, dismissOnClickOutside = false)) {
        BackHandler { close() }
        Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
            BoxWithConstraints(Modifier.safeDrawingPadding()) {
                val half = maxHeight / 2
                Column(Modifier.fillMaxSize(), Arrangement.spacedBy(8.dp), Alignment.CenterHorizontally) {
                    Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp), Arrangement.SpaceBetween, Alignment.CenterVertically) {
                        TextButton(::close, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
                        TextButton({ naming = true }, Modifier.heightIn(min = 48.dp), layout.items.isNotEmpty()) { Text("Speichern") }
                    }
                    Box(Modifier.weight(1f).padding(horizontal = 16.dp), Alignment.Center) {
                        Stage(layout, chosen, look, background, watch, { chosen = it }) { i, one -> set(layout.items.mapIndexed { k, old -> if (k == i) one else old }) }
                    }
                    Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = RoundedCornerShape(topStart = 16.dp, topEnd = 16.dp)) {
                        Column(Modifier.fillMaxWidth().heightIn(max = half).verticalScroll(rememberScrollState()).padding(vertical = 12.dp), Arrangement.spacedBy(10.dp)) {
                            Kinds(layout.items, item?.kind) { kind ->
                                val at = layout.items.indexOfFirst { it.kind == kind }
                                if (at >= 0) chosen = at
                                else if (layout.items.size < FaceLayout.MAX_ITEMS) { chosen = layout.items.size; set(layout.items + FaceLayout.fresh(kind, layout.items)) }
                            }
                            if (item == null) Hint("Tippe auf ein Element, um es hinzuzufügen.")
                            else {
                                Sizes(item.size) { n -> edit { it.copy(size = n) } }
                                Colors(item.color, look, { c -> edit { it.copy(color = c) } }) { mixing = true }
                                TextButton({ set(layout.items.filterIndexed { i, _ -> i != chosen }); chosen = -1 }, Modifier.padding(horizontal = 8.dp).heightIn(min = 48.dp)) {
                                    Text("${FaceLayout.KINDS[item.kind]} entfernen", color = MaterialTheme.colorScheme.error)
                                }
                            }
                        }
                    }
                }
            }
        }
        if (naming) {
            var name by rememberSaveable { mutableStateOf(layout.name) }
            InputDialog("Name des Zifferblatts", true, { naming = false }, { naming = false; save(layout.copy(name = FaceLayout.name(name))) }) {
                OutlinedTextField(name, { name = it.take(FaceLayout.MAX_NAME) }, Modifier.fillMaxWidth(), label = { Text("Name") }, singleLine = true)
            }
        }
        if (leaving) AlertDialog({ leaving = false }, { TextButton(cancel) { Text("Verwerfen", color = MaterialTheme.colorScheme.error) } }, dismissButton = { TextButton({ leaving = false }) { Text("Weiter gestalten") } },
            title = { Text("Änderungen verwerfen?") }, text = { Text("Das Zifferblatt ist noch nicht gespeichert.") })
        if (mixing && item != null) {
            var color by remember { mutableIntStateOf(item.rgb(look)) }
            AlertDialog({ mixing = false }, { TextButton({ mixing = false; edit { it.copy(color = "%06X".format(color)) } }) { Text("Übernehmen") } }, dismissButton = { TextButton({ mixing = false }) { Text("Abbrechen") } },
                title = { Text("Eigene Farbe") }, text = {
                    Column(Modifier.width(DIALOG).verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) {
                        Box(Modifier.fillMaxWidth().height(40.dp).background(Color(0xFF000000 or color.toLong()), RoundedCornerShape(12.dp)))
                        Mixer("editor", color, { color = it }) { color = it }
                    }
                })
        }
    }
}
@Composable private fun Hint(text: String) = Box(Modifier.padding(horizontal = 16.dp)) { Small(text) }

@Composable private fun Stage(layout: FaceLayout, chosen: Int, look: Look, background: Bitmap?, watch: WatchState, choose: (Int) -> Unit, change: (Int, FaceLayout.Item) -> Unit) {
    val face = previewFace(look.copy(face = Look.CUSTOM, faces = listOf(layout), custom = 0), watch)
    val items by rememberUpdatedState(layout.items)
    val picked by rememberUpdatedState(chosen)
    val now by rememberUpdatedState(face)
    val doChoose by rememberUpdatedState(choose)
    val doChange by rememberUpdatedState(change)
    var dragging by remember { mutableStateOf(false) }
    val accent = MaterialTheme.colorScheme.primary
    val item = layout.items.getOrNull(chosen)
    fun by(dx: Int, dy: Int): Boolean { val i = items.getOrNull(picked) ?: return false; doChange(picked, i.at(i.x + dx, i.y + dy)); return true }
    Canvas(Modifier.aspectRatio(SHAPE).clip(RoundedCornerShape(23)).background(Color.Black)
        .semantics {
            contentDescription = "Zifferblatt zum Gestalten"
            stateDescription = item?.let { "${FaceLayout.KINDS[it.kind]} ausgewählt, ${it.x} von links, ${it.y} von oben" } ?: "nichts ausgewählt"
            customActions = if (item == null) emptyList() else listOf("Nach links" to (-10 to 0), "Nach rechts" to (10 to 0), "Nach oben" to (0 to -10), "Nach unten" to (0 to 10))
                .map { (name, d) -> CustomAccessibilityAction(name) { by(d.first, d.second) } }
        }
        .pointerInput(Unit) {
            awaitEachGesture {
                val down = awaitFirstDown()
                val scale = Pictures.WIDTH / size.width.toFloat()
                val x = down.position.x * scale; val y = down.position.y * scale
                // Das ausgewählte Element hat Vorrang, sonst das kleinste unter dem Finger
                fun hit(i: FaceLayout.Item): Boolean { val s = now.extent(i); return abs(x - i.x) <= maxOf(s.width / 2, 30f) && abs(y - i.y) <= maxOf(s.height / 2, 30f) }
                val under = items.indices.filter { hit(items[it]) }.minByOrNull { n -> now.extent(items[n]).let { it.width * it.height } }
                val index = picked.takeIf { it in items.indices && hit(items[it]) && items[it].kind !in FaceLayout.ROUND } ?: under
                if (index == null) { doChoose(-1); return@awaitEachGesture }
                val from = items[index]
                var moved = false
                while (true) {
                    val e = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                    if (!e.pressed) break
                    val d = (e.position - down.position)
                    if (!moved && d.getDistance() > viewConfiguration.touchSlop) { moved = true; dragging = true; doChoose(index) }
                    if (moved) {
                        e.consume()
                        fun snap(v: Float, middle: Int) = if (abs(v - middle) < 7) middle else v.roundToInt()          // rastet in der Mitte ein
                        doChange(index, from.at(snap(from.x + d.x * scale, 205), snap(from.y + d.y * scale, 251)))
                    }
                }
                dragging = false
                if (!moved) doChoose(under ?: index)
            }
        }) {
        val scale = size.width / Pictures.WIDTH
        drawIntoCanvas {
            it.save(); it.scale(scale, scale)
            face.draw(it.nativeCanvas, background)
            it.restore()
        }
        if (item == null) return@Canvas
        val s = face.extent(item)
        val w = (s.width + 16) * scale; val h = (s.height + 10) * scale
        drawRoundRect(accent, Offset(item.x * scale - w / 2, item.y * scale - h / 2), Size(w, h), CornerRadius(8.dp.toPx()), Stroke(2.dp.toPx(), pathEffect = PathEffect.dashPathEffect(floatArrayOf(6.dp.toPx(), 5.dp.toPx()))))
        if (dragging && item.x == 205) drawLine(accent, Offset(size.width / 2, 0f), Offset(size.width / 2, size.height), 1.dp.toPx())
        if (dragging && item.y == 251) drawLine(accent, Offset(0f, 251 * scale), Offset(size.width, 251 * scale), 1.dp.toPx())
    }
}

@Composable private fun Kinds(items: List<FaceLayout.Item>, chosen: Char?, tap: (Char) -> Unit) = Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 16.dp), Arrangement.spacedBy(8.dp)) {
    val colors = MaterialTheme.colorScheme
    for ((kind, name) in FaceLayout.KINDS) {
        val there = items.any { it.kind == kind }
        Box(Modifier.heightIn(min = 48.dp).clip(RoundedCornerShape(12.dp)).background(if (there) colors.secondaryContainer else colors.surfaceContainerHigh)
            .then(if (chosen == kind) Modifier.border(2.dp, colors.primary, RoundedCornerShape(12.dp)) else Modifier)
            .selectable(chosen == kind, role = Role.Button) { tap(kind) }.semantics { stateDescription = if (chosen == kind) "ausgewählt" else if (there) "auf dem Zifferblatt" else "nicht auf dem Zifferblatt" }
            .padding(horizontal = 14.dp), Alignment.Center) {
            Text(if (there) name else "+ $name", color = if (there) colors.onSecondaryContainer else colors.onSurface, style = MaterialTheme.typography.labelLarge, maxLines = 1)
        }
    }
}
@Composable private fun Sizes(size: Int, change: (Int) -> Unit) = Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp).selectableGroup(), Arrangement.spacedBy(8.dp)) {
    listOf("Klein", "Mittel", "Gross").forEachIndexed { i, name -> Box(Modifier.weight(1f)) { Choice(name, size == i + 1) { change(i + 1) } } }
}
@Composable private fun Colors(color: String, look: Look, change: (String) -> Unit, mix: () -> Unit) = Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp).selectableGroup(), Arrangement.spacedBy(4.dp), Alignment.CenterVertically) {
    val scheme = MaterialTheme.colorScheme
    @Composable fun dot(value: String, rgb: Int, name: String) {
        val on = value.equals(color, true)
        Box(Modifier.size(48.dp).clip(CircleShape).selectable(on, role = Role.RadioButton) { change(value) }.semantics { contentDescription = name }, Alignment.Center) {
            Box(Modifier.size(36.dp).background(Color(0xFF000000 or rgb.toLong()), CircleShape).border(if (on) 3.dp else 1.dp, if (on) scheme.primary else scheme.outlineVariant, CircleShape))
        }
    }
    // Die ersten drei folgen den Farben auf der Seite Anpassen
    dot("h", look.hands, "Farbe der Zeiger"); dot("r", look.rings, "Farbe der Ringe"); dot("t", look.text, "Farbe des Texts")
    VerticalDivider(Modifier.height(28.dp).padding(horizontal = 4.dp), color = scheme.outline)
    for (c in COLORS) dot("%06X".format(c), c, "Farbe #%06X".format(c))
    TextButton(mix, Modifier.heightIn(min = 48.dp)) { Text("Eigene Farbe", maxLines = 1) }
}
