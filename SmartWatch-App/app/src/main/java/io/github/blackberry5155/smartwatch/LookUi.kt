package io.github.blackberry5155.smartwatch

import android.graphics.Bitmap
import android.graphics.RectF
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import java.time.LocalDateTime
import java.util.Locale
import kotlin.math.roundToInt

class LookPage(
    val watch: WatchState, val state: Customizer.State, val own: List<String>, val picture: suspend (String) -> Bitmap?, val change: ((Look) -> Look) -> Unit,
    val pickPhoto: () -> Unit, val removePicture: (String) -> Unit, val photo: Bitmap?, val crop: (RectF) -> Unit, val cancelCrop: () -> Unit
) {
    /** Kann die Uhr schon, was mit [Look.FIRMWARE] dazukam? */
    val new get() = watch.new
    companion object { const val FIRMWARE = "2.3.0" }
}
internal val WatchState.new get() = firmware?.let { it.isNotEmpty() && !Protocol.isNewer(Look.FIRMWARE, it) } != false
internal const val SHAPE = 410f / 502f
internal val COLORS = listOf(0xFFFFFF, 0x22E6E0, 0x2F9BFF, 0x7A5CFF, 0xE05CFF, 0xFF4F9A, 0xFF3040, 0xFF7A00, 0xFFC62E, 0x3BD12F, 0x9AA3AB)

@Composable internal fun Customize(p: LookPage, space: PaddingValues, openUpdate: () -> Unit) {
    val old = p.watch.firmware?.let { it.isEmpty() || Protocol.isNewer(LookPage.FIRMWARE, it) } == true
    val saved = p.state.look
    if (old || saved == null) {
        Column(Modifier.padding(space).padding(16.dp)) {
            Card {
                Text("Zifferblatt anpassen", Modifier.semantics { heading() }, style = MaterialTheme.typography.headlineSmall)
                if (old) { Small("Dafür braucht die Uhr die Firmware ${LookPage.FIRMWARE} oder neuer."); Big("Uhr aktualisieren", click = openUpdate) }
                else Small("Verbinde zuerst die Uhr. Danach kannst du sie hier auch einstellen, während sie schläft.")
            }
        }
        return
    }
    var look by remember(saved) { mutableStateOf(saved) }                 // folgt beim Ziehen sofort, gesendet wird am Ende
    val background by produceState<Bitmap?>(null, look.bg) { value = if (look.bg.isEmpty()) null else p.picture(look.bg) }
    p.photo?.let { Crop(it, previewFace(look, p.watch), p.crop, p.cancelCrop) }
    var editing by rememberSaveable { mutableIntStateOf(OFF) }             // Nummer des eigenen Zifferblatts, FRESH: ein neues
    var remove by rememberSaveable { mutableStateOf(false) }
    if (editing != OFF) FaceEditor(saved.faces.getOrNull(editing) ?: saved.layout?.let { it.copy(name = FaceLayout.name("Mein ${it.name}")) } ?: FaceLayout.START, saved, background, p.watch,
        { one -> p.change { it.keep(editing.takeIf { n -> n != FRESH }, one) }; editing = OFF }) { editing = OFF }
    if (remove) AlertDialog({ remove = false }, { TextButton({ remove = false; p.change { it.drop(it.custom) } }) { Text("Löschen", color = MaterialTheme.colorScheme.error) } },
        dismissButton = { TextButton({ remove = false }) { Text("Abbrechen") } }, title = { Text("„${look.faceName()}“ löschen?") }, text = { Text("Das Zifferblatt verschwindet auch von der Uhr.") })
    Column(Modifier.padding(space).fillMaxSize()) {
        Row(Modifier.fillMaxWidth().padding(16.dp), Arrangement.spacedBy(16.dp)) {
            Preview(look, background, p.watch)
            Column(Modifier.weight(1f), Arrangement.spacedBy(8.dp)) {
                Text(look.faceName(), style = MaterialTheme.typography.titleLarge)
                if (p.new) {
                    val mine = look.face == Look.CUSTOM && look.custom in look.faces.indices
                    if (mine) Second("Bearbeiten") { editing = look.custom }
                    if (look.faces.size < Look.MAX_FACES) Second(if (mine) "Als Kopie" else "Selbst gestalten") { editing = FRESH }
                    if (mine) TextButton({ remove = true }, Modifier.fillMaxWidth().heightIn(min = 48.dp)) { Text("Löschen", color = MaterialTheme.colorScheme.error) }
                }
                Status(p)
            }
        }
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(bottom = 16.dp), Arrangement.spacedBy(12.dp)) {
            Faces(p, look)
            Backgrounds(p, look) { look = it }
            Card {
                Title("Farben")
                ColorRow(if (look.face == Look.DIGITAL || look.layout?.items?.none { it.kind == 'H' } == true) "Uhrzeit" else "Zeiger", look.hands, { look = look.copy(hands = it) }) { c -> p.change { it.copy(hands = c) } }
                ColorRow("Ringe und Rahmen", look.rings, { look = look.copy(rings = it) }) { c -> p.change { it.copy(rings = c) } }
                ColorRow("Text", look.text, { look = look.copy(text = it) }) { c -> p.change { it.copy(text = c) } }
            }
            val layout = look.layout
            if (layout?.items?.any { it.kind == 'H' } == true) Card { Title("Anzeigen"); Toggle("Sekunden", look.seconds) { on -> p.change { it.copy(seconds = on) } } }
            if (layout == null) Card {
                Title("Anzeigen")
                Toggle("Schritte", look.steps) { on -> p.change { it.copy(steps = on) } }
                Toggle("Wetter", look.weather) { on -> p.change { it.copy(weather = on) } }
                Toggle("Akku", look.battery) { on -> p.change { it.copy(battery = on) } }
                Toggle("Nachrichtenzähler", look.messages) { on -> p.change { it.copy(messages = on) } }
                Toggle("Datum", look.date) { on -> p.change { it.copy(date = on) } }
                if (look.face != Look.DIGITAL) Toggle("Digitalzeit", look.digital) { on -> p.change { it.copy(digital = on) } }
                Toggle("Sekunden", look.seconds) { on -> p.change { it.copy(seconds = on) } }
            }
            Replies(look.replies) { all -> p.change { it.copy(replies = all) } }
            if (p.new) Quiet(look, p.change)
            if (p.watch.firmware.let { !it.isNullOrEmpty() && !Protocol.isNewer(Look.MAP_FIRMWARE, it) }) Card {
                Title("Karte")
                Row(Modifier.fillMaxWidth().selectableGroup(), Arrangement.spacedBy(8.dp)) {
                    listOf("Automatisch", "Hell", "Dunkel").forEachIndexed { i, name -> FilterChip(look.mapLook == i, { p.change { it.copy(mapLook = i) } }, { Text(name) }, Modifier.heightIn(min = 48.dp)) }
                }
                Small("Automatisch heisst: dunkel, sobald es draussen dunkel ist.")
                Toggle("Dreht sich in Fahrtrichtung", look.mapTurn) { on -> p.change { it.copy(mapTurn = on) } }
            }
            Card {
                Title("Einstellungen der Uhr")
                Slide("Helligkeit", look.brightness, 10, 100, 5, { "$it %" }) { v -> p.change { it.copy(brightness = v) } }
                Slide("Display aus nach", look.timeout, 10, 120, 5, { "$it s" }) { v -> p.change { it.copy(timeout = v) } }
                Slide("Schrittziel", look.goal, 1000, 30000, 500, { "%,d".format(Locale.GERMAN, it) }) { v -> p.change { it.copy(goal = v) } }
                Toggle("Vibration", look.vibration) { on -> p.change { it.copy(vibration = on) } }
                Toggle("Nachrichten anzeigen", look.popup) { on -> p.change { it.copy(popup = on) } }
                Toggle("24-Stunden-Format", look.hour24) { on -> p.change { it.copy(hour24 = on) } }
                Toggle("Tempo in mph", look.mph) { on -> p.change { it.copy(mph = on) } }
                Toggle("WLAN", look.wifi) { on -> p.change { it.copy(wifi = on) } }
                Toggle("Energiesparmodus", look.saver) { on -> p.change { it.copy(saver = on) } }
            }
        }
    }
}

private class Shown(val look: Look, val background: Bitmap?)
/** Ein anderes Zifferblatt oder Bild blendet über, Farben folgen dem Finger sofort. */
@Composable private fun Preview(look: Look, background: Bitmap?, watch: WatchState) =
    AnimatedContent(Shown(look, background), Modifier.width(158.dp).aspectRatio(SHAPE).clip(RoundedCornerShape(37.dp)).background(Color.Black).semantics { contentDescription = "Vorschau des Zifferblatts" },
        { fadeIn(soft()) togetherWith fadeOut(soft(NORMAL, 60)) }, label = "vorschau", contentKey = { Triple(it.look.face, it.look.custom, it.background) }) { one ->
        val face = previewFace(one.look, watch)
        Canvas(Modifier.fillMaxSize()) {
            drawIntoCanvas {
                it.save()
                it.scale(size.width / Pictures.WIDTH, size.height / Pictures.HEIGHT)
                face.draw(it.nativeCanvas, one.background)
                it.restore()
            }
        }
    }
private const val OFF = -1
private const val FRESH = 100
/** Mit echten Schritten und echtem Akku; 10:09:36, weil die Zeiger so am wenigsten verdecken. */
@Composable internal fun previewFace(look: Look, watch: WatchState): WatchFace {
    val now = remember { LocalDateTime.now().withHour(10).withMinute(9).withSecond(36) }
    return remember(look, watch.steps, watch.battery) { WatchFace(look, now, watch.steps.values.lastOrNull()?.takeIf { it > 0 } ?: 6512, watch.battery.takeIf { it >= 0 } ?: 87) }
}

@Composable private fun Faces(p: LookPage, look: Look) = Card {
    val colors = MaterialTheme.colorScheme
    Title("Zifferblatt")
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).selectableGroup(), Arrangement.spacedBy(10.dp)) {
        @Composable fun tile(name: String, one: Look, on: Boolean) {
            val face = previewFace(one.copy(bg = ""), p.watch)
            Column(Modifier.width(84.dp * LocalDensity.current.fontScale.coerceIn(1f, 1.6f)).clip(RoundedCornerShape(12.dp)).selectable(on, role = Role.RadioButton) { p.change { it.copy(face = one.face, custom = one.custom) } }.padding(4.dp),
                Arrangement.spacedBy(6.dp), Alignment.CenterHorizontally) {
                Canvas(Modifier.width(76.dp).aspectRatio(SHAPE).clip(RoundedCornerShape(16.dp)).border(if (on) 3.dp else 1.dp, if (on) colors.primary else colors.outlineVariant, RoundedCornerShape(16.dp))) {
                    drawIntoCanvas {
                        it.save()
                        it.scale(size.width / Pictures.WIDTH, size.height / Pictures.HEIGHT)
                        face.draw(it.nativeCanvas, null)
                        it.restore()
                    }
                }
                Text(name, style = MaterialTheme.typography.labelMedium, maxLines = 2, textAlign = androidx.compose.ui.text.style.TextAlign.Center, color = if (on) colors.primary else colors.onSurface)
            }
        }
        look.faces.takeIf { p.new }?.forEachIndexed { i, f -> key(i) { tile(f.name, look.copy(face = Look.CUSTOM, custom = i), look.face == Look.CUSTOM && look.custom == i) } }
        for (i in 0 until if (p.new) Look.CUSTOM else Look.AGENDA) key("f$i") { tile(look.copy(face = i).faceName(), look.copy(face = i), look.face == i) }
    }
    if (!p.new) Small("Mehr und eigene Zifferblätter gehen ab Firmware ${Look.FIRMWARE}.")
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable private fun Quiet(look: Look, change: ((Look) -> Look) -> Unit) = Card {
    var pick by rememberSaveable { mutableIntStateOf(0) }                    // 1: Beginn, 2: Ende
    fun clock(m: Int) = "%02d:%02d".format(m / 60, m % 60)
    Title("Ruhezeit")
    Toggle("Nachts in Ruhe lassen", look.quiet) { on -> change { it.copy(quiet = on) } }
    Small("Die Uhr schaut dann nur alle 30 Minuten nach Nachrichten und vibriert nicht. Das spart Akku. Wecker, Timer und Anrufe melden sich trotzdem.")
    if (!look.quiet) return@Card
    Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp)) {
        Box(Modifier.weight(1f)) { Second("Von ${clock(look.quietFrom)}") { pick = 1 } }
        Box(Modifier.weight(1f)) { Second("Bis ${clock(look.quietTo)}") { pick = 2 } }
    }
    if (look.quietFrom == look.quietTo) Small("Beginn und Ende sind gleich: Es gibt keine Ruhezeit.", MaterialTheme.colorScheme.error)
    if (pick == 0) return@Card
    val now = if (pick == 1) look.quietFrom else look.quietTo
    val time = key(pick) { rememberTimePickerState(now / 60, now % 60, true) }
    AlertDialog({ pick = 0 }, { TextButton({ val m = time.hour * 60 + time.minute; val first = pick == 1; pick = 0; change { if (first) it.copy(quietFrom = m) else it.copy(quietTo = m) } }) { Text("Speichern") } },
        dismissButton = { TextButton({ pick = 0 }) { Text("Abbrechen") } }, title = { Text(if (pick == 1) "Ruhezeit beginnt" else "Ruhezeit endet") }, text = { TimeInput(time) })
}

@Composable internal fun Choice(name: String, on: Boolean, click: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    val tick = rememberTick()
    val back by animateColorAsState(if (on) colors.secondaryContainer else colors.surfaceContainer, soft(), label = "wahl")
    val front by animateColorAsState(if (on) colors.onSecondaryContainer else colors.onSurface, soft(), label = "schrift")
    Box(Modifier.fillMaxWidth().heightIn(min = 48.dp).clip(RoundedCornerShape(12.dp)).background(back)
        .selectable(on, role = Role.RadioButton) { if (!on) tick(); click() }, Alignment.Center) {
        Text(name, color = front, style = MaterialTheme.typography.labelLarge, maxLines = 1, softWrap = false)
    }
}
@Composable internal fun Status(p: LookPage) {
    val s = p.state
    Column(Modifier.semantics { liveRegion = LiveRegionMode.Polite }, Arrangement.spacedBy(6.dp)) {
        when {
            s.progress != null -> { Small("Bild wird übertragen"); Bar(s.progress) }
            s.error != null -> Small(s.error, MaterialTheme.colorScheme.error)
            s.waiting && !p.watch.awake -> Small("Wird übernommen, sobald die Uhr wach ist.")
        }
    }
}

@Composable private fun Backgrounds(p: LookPage, look: Look, show: (Look) -> Unit) = Card {
    val colors = MaterialTheme.colorScheme
    Title("Hintergrund")
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).selectableGroup(), Arrangement.spacedBy(10.dp)) {
        val tile = Modifier.width(76.dp).aspectRatio(SHAPE).clip(RoundedCornerShape(16.dp))
        Box(tile.background(colors.surfaceContainerHighest).clickable(role = Role.Button, onClick = p.pickPhoto), Alignment.Center) { Text(if (LocalDensity.current.fontScale > 1.3f) "Foto" else "Eigenes Foto", Modifier.padding(6.dp), style = MaterialTheme.typography.labelMedium, textAlign = androidx.compose.ui.text.style.TextAlign.Center) }
        @Composable fun choice(id: String, name: String, content: @Composable BoxScope.() -> Unit) = Box(
            tile.then(if (look.bg == id) Modifier.border(3.dp, colors.primary, RoundedCornerShape(16.dp)) else Modifier)
                .selectable(look.bg == id, role = Role.RadioButton) { p.change { it.copy(bg = id) } }.semantics { contentDescription = name }, Alignment.Center, content = content)
        choice("", "Ohne Bild") { Box(Modifier.matchParentSize().background(Color.Black)); Text("Ohne", color = Color.White, style = MaterialTheme.typography.labelMedium); Selected(look.bg.isEmpty()) }
        p.own.forEachIndexed { i, id -> key(id) { choice(id, "Eigenes Bild ${i + 1}") { Thumbnail(id, p.picture); Selected(look.bg == id) } } }
        Pictures.DESIGNS.keys.forEachIndexed { i, id -> key(id) { choice(id, "Bild ${i + 1}") { Thumbnail(id, p.picture); Selected(look.bg == id) } } }
    }
    if (look.bg.isEmpty()) return@Card
    Slide("Abdunkeln", look.dim, 0, 80, 5, { "$it %" }, { show(look.copy(dim = it)) }) { v -> p.change { it.copy(dim = v) } }
    if (look.bg in p.own) TextButton({ p.removePicture(look.bg) }, Modifier.heightIn(min = 48.dp)) { Text("Dieses Bild löschen", color = colors.error) }
}
@Composable private fun BoxScope.Selected(on: Boolean) {
    if (on) Box(Modifier.matchParentSize().border(3.dp, MaterialTheme.colorScheme.primary, RoundedCornerShape(16.dp)))
}
@Composable private fun BoxScope.Thumbnail(id: String, load: suspend (String) -> Bitmap?) {
    val small by produceState<androidx.compose.ui.graphics.ImageBitmap?>(null, id) { value = load(id)?.let { Bitmap.createScaledBitmap(it, 205, 251, true).asImageBitmap() } }
    Box(Modifier.matchParentSize().background(MaterialTheme.colorScheme.surfaceContainerHighest))
    small?.let { Image(it, null, Modifier.matchParentSize(), contentScale = ContentScale.Crop) }
}

@Composable private fun ColorRow(name: String, color: Int, live: (Int) -> Unit, done: (Int) -> Unit) {
    var open by rememberSaveable(name) { mutableStateOf(false) }
    val scheme = MaterialTheme.colorScheme
    fun solid(c: Int) = Color(0xFF000000 or c.toLong())
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).clickable(onClickLabel = if (open) "Schliessen" else "Ändern", role = Role.Button) { open = !open }.heightIn(min = 52.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.weight(1f))
        Box(Modifier.size(32.dp).background(solid(color), CircleShape).border(1.dp, scheme.outline, CircleShape))
    }
    if (!open) return
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), Arrangement.spacedBy(4.dp)) {
        for (c in COLORS) Box(Modifier.size(48.dp).clip(CircleShape).selectable(c == color, role = Role.RadioButton) { done(c) }.semantics { contentDescription = "Farbe #%06X".format(c) }, Alignment.Center) {
            Box(Modifier.size(36.dp).background(solid(c), CircleShape).border(if (c == color) 3.dp else 1.dp, if (c == color) scheme.primary else scheme.outlineVariant, CircleShape))
        }
    }
    Mixer(name, color, live, done)
}
/** Farbe aus Farbton, Sättigung und Helligkeit. */
@Composable internal fun Mixer(name: String, color: Int, live: (Int) -> Unit, done: (Int) -> Unit) {
    // Farbton und Sättigung merken: Bei Grau und Schwarz gingen sie sonst beim Ziehen verloren
    val hsv = remember(name) { FloatArray(3) }
    var shown by remember(name) { mutableIntStateOf(-1) }
    if (shown != color) { android.graphics.Color.colorToHSV(color or 0xFF000000.toInt(), hsv); shown = color }
    fun set(i: Int, v: Float): Int { hsv[i] = v; return (android.graphics.Color.HSVToColor(hsv) and 0xFFFFFF).also { shown = it } }
    Slide("Farbton", hsv[0].roundToInt(), 0, 360, 1, { "$it°" }, { live(set(0, it.toFloat())) }) { done(set(0, it.toFloat())) }
    Slide("Sättigung", (hsv[1] * 100).roundToInt(), 0, 100, 1, { "$it %" }, { live(set(1, it / 100f)) }) { done(set(1, it / 100f)) }
    Slide("Helligkeit der Farbe", (hsv[2] * 100).roundToInt(), 0, 100, 1, { "$it %" }, { live(set(2, it / 100f)) }) { done(set(2, it / 100f)) }
}

@Composable private fun Slide(name: String, value: Int, low: Int, high: Int, step: Int, text: (Int) -> String, live: (Int) -> Unit = {}, done: (Int) -> Unit) {
    var now by remember(value) { mutableIntStateOf(value.coerceIn(low, high)) }
    val tick = rememberTick(); val coarse = (high - low) / step <= 40                // feine Regler würden nur brummen
    Column {
        Row(Modifier.fillMaxWidth()) { Text(name, Modifier.weight(1f)); Text(text(now), color = MaterialTheme.colorScheme.onSurfaceVariant) }
        Slider(now.toFloat(), { v -> val next = (v / step).roundToInt() * step; if (next != now) { now = next; if (coarse) tick(); live(next) } },
            Modifier.semantics { contentDescription = name; stateDescription = text(now) }, valueRange = low.toFloat()..high.toFloat(), onValueChangeFinished = { done(now) })
    }
}

@Composable private fun Replies(all: List<String>, change: (List<String>) -> Unit) = Card {
    Title("Schnellantworten")
    if (all.isEmpty()) Small("Die Uhr zeigt nur Sprechen und Eigener Text.")
    for (r in all) Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(r, Modifier.weight(1f))
        TextButton({ change(all - r) }, Modifier.heightIn(min = 48.dp).semantics { contentDescription = "$r löschen" }) { Text("Löschen") }
    }
    if (all.size >= Look.MAX_REPLIES) return@Card Small("Mehr als ${Look.MAX_REPLIES} Antworten passen nicht auf die Uhr.")
    var text by rememberSaveable { mutableStateOf("") }
    val clean = Protocol.watchName(text).take(Look.MAX_REPLY)              // die Uhr kennt keine Emojis
    fun add() { if (clean.isNotEmpty() && clean !in all) { change(all + clean); text = "" } }
    OutlinedTextField(text, { text = it.take(Look.MAX_REPLY) }, Modifier.fillMaxWidth(), label = { Text("Neue Antwort") }, singleLine = true,
        supportingText = if (text.isNotBlank() && clean != text.trim()) { { Text("Emojis kann die Uhr nicht anzeigen.") } } else null,
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done), keyboardActions = KeyboardActions(onDone = { add() }))
    Second("Hinzufügen", clean.isNotEmpty() && clean !in all, ::add)
}

/** Ausschnitt in der Form des Displays: [center] in Bildpunkten des Fotos, [zoom] ab 1 (so viel wie möglich). */
internal class Cut(val width: Int, val height: Int) {
    private val base = minOf(width.toFloat(), height * SHAPE)
    var zoom = 1f; private set
    var x = width / 2f; private set
    var y = height / 2f; private set
    val area get() = (base / zoom / 2).let { RectF(x - it, y - it / SHAPE, x + it, y + it / SHAPE) }
    /** [dx], [dy]: Anteil an der Breite des Ausschnitts. */
    fun move(dx: Float, dy: Float, factor: Float) {
        zoom = (zoom * factor).coerceIn(1f, 8f)
        val half = base / zoom / 2
        x = (x - dx * half * 2).coerceIn(half, maxOf(half, width - half))
        y = (y - dy * half * 2).coerceIn(half / SHAPE, maxOf(half / SHAPE, height - half / SHAPE))
    }
}
@Composable private fun Crop(photo: Bitmap, face: WatchFace, done: (RectF) -> Unit, cancel: () -> Unit) = Dialog(cancel, DialogProperties(usePlatformDefaultWidth = false)) {
    val cut = remember(photo) { Cut(photo.width, photo.height) }
    var version by remember { mutableIntStateOf(0) }
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(Modifier.safeDrawingPadding().padding(16.dp), Arrangement.spacedBy(12.dp), Alignment.CenterHorizontally) {
            Text("Ausschnitt wählen", Modifier.semantics { heading() }, style = MaterialTheme.typography.headlineSmall)
            Small("So sieht es auf der Uhr aus. Mit einem Finger verschieben, mit zwei Fingern vergrössern.")
            Box(Modifier.weight(1f).fillMaxWidth(), Alignment.Center) {
                Canvas(Modifier.aspectRatio(SHAPE).clip(RoundedCornerShape(23)).clipToBounds().background(Color.Black)
                    .semantics { contentDescription = "Gewählter Ausschnitt mit dem Zifferblatt darüber" }
                    .pointerInput(photo) { detectTransformGestures { _, pan, zoom, _ -> cut.move(pan.x / size.width, pan.y / size.width, zoom); version++ } }) {
                    version
                    val a = cut.area
                    val source = android.graphics.Rect(a.left.roundToInt(), a.top.roundToInt(), a.right.roundToInt(), a.bottom.roundToInt())
                    drawIntoCanvas { it.nativeCanvas.drawBitmap(photo, source, RectF(0f, 0f, size.width, size.height), android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG)) }
                    drawIntoCanvas {
                        it.save()
                        it.scale(size.width / Pictures.WIDTH, size.height / Pictures.HEIGHT)
                        face.over(it.nativeCanvas, true)
                        it.restore()
                    }
                }
            }
            Big("Als Hintergrund verwenden") { done(cut.area) }
            Second("Abbrechen", click = cancel)
        }
    }
}
