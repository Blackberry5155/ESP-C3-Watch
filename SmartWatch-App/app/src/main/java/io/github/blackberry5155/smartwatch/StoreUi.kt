package io.github.blackberry5155.smartwatch

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.gestures.scrollBy
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.selection.toggleable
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.layout.positionInParent
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.zIndex
import kotlin.math.roundToInt

@Composable internal fun Store(p: LookPage, space: PaddingValues, openUpdate: () -> Unit) {
    val old = p.watch.firmware?.let { it.isEmpty() || Protocol.isNewer(WatchApp.FIRMWARE, it) } == true
    val look = p.state.look
    if (old || look == null) {
        Column(Modifier.padding(space).padding(16.dp)) {
            Card {
                Text("Apps der Uhr", Modifier.semantics { heading() }, style = MaterialTheme.typography.headlineSmall)
                if (old) { Small("Apps auswählen, Wecker und Notizen gehen ab Firmware ${WatchApp.FIRMWARE}."); Big("Uhr aktualisieren", click = openUpdate) }
                else Small("Verbinde zuerst die Uhr. Danach kannst du sie hier auch einrichten, während sie schläft.")
            }
        }
        return
    }
    var part by rememberSaveable { mutableIntStateOf(0) }
    Column(Modifier.padding(space).fillMaxSize()) {
        FlowRow(Modifier.fillMaxWidth().padding(16.dp).selectableGroup(), Arrangement.spacedBy(8.dp), Arrangement.spacedBy(8.dp), maxItemsInEachRow = if (LocalDensity.current.fontScale > 1.3f) 2 else 4) {
            listOf("Apps", "Wecker", "Timer", "Notizen").forEachIndexed { i, name -> Box(Modifier.weight(1f)) { Choice(name, part == i) { part = i } } }
        }
        AnimatedContent(part, Modifier.weight(1f), { turn(targetState.compareTo(initialState)) }, label = "teil") { part ->
            val scroll = rememberScrollState()
            var height by remember { mutableIntStateOf(0) }
            Column(Modifier.fillMaxSize().onSizeChanged { height = it.height }.verticalScroll(scroll).padding(horizontal = 16.dp).padding(bottom = 16.dp), Arrangement.spacedBy(12.dp)) {
                Status(p)
                when (part) {
                    0 -> Apps(look.apps.filter { WatchApp.of(it) != null }, p.watch.firmware, scroll, { height }) { edit -> p.change { it.copy(apps = edit(it.apps)) } }
                    1 -> Alarms(look) { edit -> p.change { it.copy(alarms = edit(it.alarms)) } }
                    2 -> if (p.new) Timers(look) { edit -> p.change { it.copy(timers = edit(it.timers)) } }
                        else Card { Title("Timer"); Small("Timer mit Namen gehen ab Firmware ${Look.FIRMWARE}."); Big("Uhr aktualisieren", click = openUpdate) }
                    else -> Notes(look) { edit -> p.change { it.copy(notes = edit(it.notes)) } }
                }
            }
        }
    }
}

// ---------- Apps ----------
@Composable private fun Apps(apps: List<String>, firmware: String?, scroll: ScrollState, viewport: () -> Int, change: ((List<String>) -> List<String>) -> Unit) {
    val rest = WatchApp.ALL.filter { it.id !in apps && WatchApp.fits(it.id, firmware) }
    Surface(Modifier.fillMaxWidth(), RoundedCornerShape(16.dp), MaterialTheme.colorScheme.surfaceContainer) {
        Column(Modifier.animateContentSize(soft()).padding(vertical = 16.dp)) {
            Column(Modifier.padding(horizontal = 16.dp), Arrangement.spacedBy(4.dp)) {
                Title("Auf der Uhr")
                Small("Am Griff rechts ziehen, um die Reihenfolge zu ändern. Mehr und Optionen bleiben immer.")
            }
            Order(apps, scroll, viewport, change)
        }
    }
    Card {
        Title("Zum Hinzufügen")
        if (rest.isEmpty()) Small("Alle Apps sind auf der Uhr.")
        for (a in rest) key(a.id) {
            Row(Modifier.fillMaxWidth().heightIn(min = 64.dp), Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
                AppIcon(a)
                Column(Modifier.weight(1f)) { Text(a.name); Small(a.about) }
                FilledTonalButton({ change { WatchApp.add(it, a.id) } }, Modifier.heightIn(min = 48.dp).semantics { contentDescription = "${a.name} hinzufügen" }) { Text("Holen") }
            }
        }
    }
}
@Composable private fun AppIcon(a: WatchApp) = Box(Modifier.size(40.dp).background(Color(0xFF000000 or a.color.toLong()), CircleShape), Alignment.Center) {
    when {
        a.drawn != null -> Icon(a.drawn, null, Modifier.size(22.dp), Color.White)
        a.icon != 0 -> Icon(painterResource(a.icon), null, Modifier.size(22.dp), Color.White)
        else -> Text(a.name.take(1), Modifier.clearAndSetSemantics { }, Color.White)
    }
}

/** Beim Ziehen verschieben sich die Zeilen nur in der Anzeige; die neue Reihenfolge gilt nach dem Loslassen. */
@Composable private fun Order(apps: List<String>, scroll: ScrollState, viewport: () -> Int, change: ((List<String>) -> List<String>) -> Unit) {
    val row = 64.dp
    val tick = rememberTick()
    val rowPx = with(LocalDensity.current) { row.toPx() }
    var dragged by remember { mutableStateOf<String?>(null) }
    var offset by remember { mutableFloatStateOf(0f) }
    var top by remember { mutableFloatStateOf(0f) }                          // Lage der Liste im gescrollten Inhalt
    val now by rememberUpdatedState(apps)
    val from = apps.indexOf(dragged)
    val to = if (from < 0) -1 else (from + (offset / rowPx).roundToInt()).coerceIn(0, apps.lastIndex)
    // Jeder Platz ist unter dem Finger zu spüren
    var place by remember { mutableIntStateOf(-1) }
    LaunchedEffect(to) { if (to >= 0 && place >= 0 && to != place) tick(); place = to }
    // Am Rand weiterscrollen, sonst käme man nicht ans andere Ende der Liste
    LaunchedEffect(dragged) {
        while (dragged != null) {
            withFrameNanos { }
            val y = top + now.indexOf(dragged) * rowPx + offset - scroll.value
            val speed = if (y < 0) -rowPx / 8 else if (y + rowPx > viewport()) rowPx / 8 else 0f
            if (speed != 0f) offset += scroll.scrollBy(speed)
        }
    }
    Column(Modifier.onGloballyPositioned { list -> top = list.positionInParent().y + (list.parentLayoutCoordinates?.parentLayoutCoordinates?.positionInParent()?.y ?: 0f) }) {
        apps.forEachIndexed { i, id -> key(id) {
            val a = WatchApp.of(id)!!
            val mine = id == dragged
            val away = if (from < 0 || mine) 0f else if (i in (from + 1)..to) -rowPx else if (i in to until from) rowPx else 0f
            // Nach dem Loslassen steht die Zeile schon an ihrem Platz: dann nicht nochmals gleiten
            val shift by animateFloatAsState(away, if (from < 0) snap() else androidx.compose.animation.core.spring(stiffness = 700f), label = "platz")
            fun move(by: Int): Boolean { change { all -> all.indexOf(id).let { if (it < 0) all else WatchApp.move(all, it, it + by) } }; return true }
            Row(Modifier.fillMaxWidth().zIndex(if (mine) 1f else 0f).graphicsLayer { translationY = if (mine) offset else shift; shadowElevation = if (mine) 8.dp.toPx() else 0f }
                .background(if (mine) MaterialTheme.colorScheme.surfaceContainerHighest else MaterialTheme.colorScheme.surfaceContainer).height(row).padding(start = 16.dp, end = 4.dp)
                .semantics {
                    customActions = listOfNotNull(
                        if (i > 0) CustomAccessibilityAction("Nach oben") { move(-1) } else null,
                        if (i < apps.lastIndex) CustomAccessibilityAction("Nach unten") { move(1) } else null)
                }, Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
                AppIcon(a)
                Text(a.name, Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (!a.fixed) TextButton({ change { it - id } }, Modifier.heightIn(min = 48.dp).semantics { contentDescription = "${a.name} entfernen" }) {
                    if (LocalDensity.current.fontScale > 1.3f) Icon(painterResource(R.drawable.ic_remove), null) else Text("Entfernen", maxLines = 1)      // Platz für den Namen
                }
                Box(Modifier.size(48.dp).semantics { contentDescription = "${a.name} verschieben" }.pointerInput(id) {
                    detectVerticalDragGestures(
                        onDragStart = { offset = 0f; dragged = id; tick() },
                        onDragCancel = { dragged = null },
                        onDragEnd = {
                            val start = now.indexOf(id)
                            val target = (start + (offset / rowPx).roundToInt()).coerceIn(0, now.lastIndex)
                            dragged = null
                            if (start >= 0 && target != start) change { WatchApp.move(now, start, target) }
                        }
                    ) { e, d -> e.consume(); offset += d }
                }, Alignment.Center) { Icon(painterResource(R.drawable.ic_grip), null, tint = MaterialTheme.colorScheme.onSurfaceVariant) }
            }
        } }
    }
}

// ---------- Wecker ----------
private val DAYS = listOf("Mo", "Di", "Mi", "Do", "Fr", "Sa", "So")
private val DAY_NAMES = listOf("Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag", "Sonntag")
internal fun dayText(days: Int) = when (days) {
    0 -> "Einmal"; 127 -> "Jeden Tag"; 31 -> "Montag bis Freitag"; 96 -> "Samstag und Sonntag"
    else -> DAYS.filterIndexed { i, _ -> days shr i and 1 == 1 }.joinToString(", ")
}
private fun WakeTime.clock() = "%02d:%02d".format(minutes / 60, minutes % 60)

@Composable private fun Alarms(look: Look, change: ((List<WakeTime>) -> List<WakeTime>) -> Unit) = Card {
    val colors = MaterialTheme.colorScheme
    var open by rememberSaveable { mutableIntStateOf(-1) }                   // Nummer des Weckers, NEW: ein neuer
    fun save(all: List<WakeTime>) { change { all.sortedBy { it.minutes } } }
    Title("Wecker")
    val tick = rememberSwitchTick()
    Small("Die Uhr vibriert, auch aus dem Schlaf. BOOT oder „Schlummern“ gibt dir 10 Minuten mehr.")
    if (!look.vibration) Small("Der Wecker vibriert auch, wenn die Vibration sonst ausgeschaltet ist.")
    look.alarms.forEachIndexed { i, a ->
        Row(Modifier.fillMaxWidth().heightIn(min = 72.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f).clip(RoundedCornerShape(8.dp)).clickable(onClickLabel = "Bearbeiten", role = Role.Button) { open = i }.padding(vertical = 8.dp)) {
                Text(a.clock(), style = MaterialTheme.typography.headlineMedium, color = if (a.on) colors.onSurface else colors.onSurfaceVariant)
                Small(dayText(a.days))
            }
            Switch(a.on, { on -> tick(on); save(look.alarms.toMutableList().also { it[i] = a.copy(on = on) }) }, Modifier.semantics { contentDescription = "Wecker ${a.clock()}" })
        }
    }
    if (look.alarms.size < Look.MAX_ALARMS) Second("Neuer Wecker") { open = NEW } else Small("Mehr als ${Look.MAX_ALARMS} Wecker passen nicht auf die Uhr.")
    if (WatchApp.of("alarm")!!.id !in look.apps) Small("Die App Wecker ist nicht auf der Uhr. Die Wecker klingeln trotzdem.")
    val now = look.alarms.getOrNull(open)
    if (now != null || open == NEW) AlarmDialog(now, { open = -1 }, { save(look.alarms - now!!); open = -1 }) { new ->
        save(if (now == null) look.alarms + new else look.alarms.toMutableList().also { it[open] = new })
        open = -1
    }
}
private const val NEW = 100

@OptIn(ExperimentalMaterial3Api::class)
@Composable private fun AlarmDialog(now: WakeTime?, close: () -> Unit, delete: () -> Unit, save: (WakeTime) -> Unit) = Dialog(close) {
    val time = rememberTimePickerState((now?.minutes ?: 420) / 60, (now?.minutes ?: 420) % 60, true)
    var days by rememberSaveable { mutableIntStateOf(now?.days ?: 0) }
    val colors = MaterialTheme.colorScheme
    Surface(shape = RoundedCornerShape(24.dp), color = colors.surfaceContainerHigh) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(20.dp), Arrangement.spacedBy(12.dp), Alignment.CenterHorizontally) {
            Title(if (now == null) "Neuer Wecker" else "Wecker ändern")
            TimeInput(time)
            Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(4.dp)) {
                DAYS.forEachIndexed { i, name ->
                    val on = days shr i and 1 == 1
                    Box(Modifier.weight(1f).height(48.dp).clip(RoundedCornerShape(12.dp)).background(if (on) colors.primary else colors.surfaceContainerHighest)
                        .toggleable(on, role = Role.Checkbox) { days = days xor (1 shl i) }.semantics { contentDescription = DAY_NAMES[i] }, Alignment.Center) {
                        Text(name, Modifier.clearAndSetSemantics { }, color = if (on) colors.onPrimary else colors.onSurface, style = MaterialTheme.typography.labelLarge, maxLines = 1)
                    }
                }
            }
            Small(if (days == 0) "Kein Tag gewählt: klingelt nur einmal." else dayText(days))
            Big("Speichern") { save(WakeTime(time.hour * 60 + time.minute, days)) }
            Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween) {
                TextButton(close, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
                if (now != null) TextButton(delete, Modifier.heightIn(min = 48.dp)) { Text("Löschen", color = colors.error) }
            }
        }
    }
}

// ---------- Timer ----------
internal fun lengthText(s: Int) = listOfNotNull(if (s >= 3600) "${s / 3600} Std." else null, if (s / 60 % 60 > 0) "${s / 60 % 60} Min." else null, if (s % 60 > 0) "${s % 60} Sek." else null).joinToString(" ")

@Composable private fun Timers(look: Look, change: ((List<Countdown>) -> List<Countdown>) -> Unit) = Card {
    var open by rememberSaveable { mutableIntStateOf(-1) }
    Title("Timer")
    Small("Zum Starten auf der Uhr antippen. Es können mehrere gleichzeitig laufen, auch im Schlaf.")
    look.timers.forEachIndexed { i, t ->
        Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).clickable(onClickLabel = "Bearbeiten", role = Role.Button) { open = i }.heightIn(min = 64.dp).padding(vertical = 8.dp), Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) { Text(t.name); Small(lengthText(t.seconds)) }
            Text("Ändern", color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.labelLarge)
        }
    }
    if (look.timers.size < Look.MAX_TIMERS) Second("Neuer Timer") { open = NEW } else Small("Mehr als ${Look.MAX_TIMERS} Timer passen nicht auf die Uhr.")
    if ("timers" !in look.apps) Small("Die App Timer ist nicht auf der Uhr. Hole sie auf der Seite Apps.")
    val now = look.timers.getOrNull(open)
    if (now != null || open == NEW) TimerDialog(now, { open = -1 }, { val i = open; open = -1; change { all -> all.filterIndexed { k, _ -> k != i } } }) { new ->
        val i = open
        open = -1
        change { all -> if (now == null) all + new else all.mapIndexed { k, t -> if (k == i) new else t } }
    }
}
@Composable private fun TimerDialog(now: Countdown?, close: () -> Unit, delete: () -> Unit, save: (Countdown) -> Unit) = Dialog(close) {
    val colors = MaterialTheme.colorScheme
    var name by rememberSaveable { mutableStateOf(now?.name.orEmpty()) }
    val start = now?.seconds ?: 300
    var h by rememberSaveable { mutableStateOf("${start / 3600}") }
    var m by rememberSaveable { mutableStateOf("${start / 60 % 60}") }
    var s by rememberSaveable { mutableStateOf("${start % 60}") }
    val hours = h.toIntOrNull() ?: 0; val minutes = m.toIntOrNull() ?: 0; val rest = s.toIntOrNull() ?: 0
    val seconds = hours * 3600 + minutes * 60 + rest
    val fine = seconds in 1 until 24 * 3600
    Surface(shape = RoundedCornerShape(24.dp), color = colors.surfaceContainerHigh) {
        Column(Modifier.width(DIALOG + 40.dp).verticalScroll(rememberScrollState()).padding(20.dp), Arrangement.spacedBy(12.dp), Alignment.CenterHorizontally) {
            Title(if (now == null) "Neuer Timer" else "Timer ändern")
            OutlinedTextField(name, { name = it.take(Look.MAX_TIMER) }, Modifier.fillMaxWidth(), label = { Text("Name, zum Beispiel Pasta") }, singleLine = true, keyboardOptions = KeyboardOptions(imeAction = ImeAction.Next))
            Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp)) {
                @Composable fun field(text: String, label: String, set: (String) -> Unit) = OutlinedTextField(text, { set(it.filter { c -> c in '0'..'9' }.take(2)) }, Modifier.weight(1f), label = { Text(label, maxLines = 1) }, singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = androidx.compose.ui.text.input.KeyboardType.Number, imeAction = ImeAction.Next))
                field(h, "Std.") { h = it }; field(m, "Min.") { m = it }; field(s, "Sek.") { s = it }
            }
            Small(if (seconds == 0) "Wie lange soll er laufen?" else if (!fine) "Höchstens 23 Std. 59 Min. 59 Sek." else lengthText(seconds), if (fine || seconds == 0) colors.onSurfaceVariant else colors.error)
            Big("Speichern", fine) { save(Countdown(seconds, Look.timerName(name))) }
            Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween) {
                TextButton(close, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
                if (now != null) TextButton(delete, Modifier.heightIn(min = 48.dp)) { Text("Löschen", color = colors.error) }
            }
        }
    }
}

// ---------- Notizen ----------
@Composable private fun Notes(look: Look, change: ((List<Memo>) -> List<Memo>) -> Unit) = Card {
    val notes = look.notes
    Title("Notizen")
    if (notes.isEmpty()) Small("Zum Beispiel eine Einkaufsliste. Abhaken kannst du hier und an der Uhr.")
    var text by rememberSaveable { mutableStateOf("") }
    val clean = Look.noteText(text)                                          // die Uhr kennt keine Emojis
    val room = Look.fits(notes + Memo(false, clean))
    fun add() { if (clean.isNotEmpty() && room) { change { it + Memo(false, clean) }; text = "" } }
    OutlinedTextField(text, { text = it.take(200) }, Modifier.fillMaxWidth(), label = { Text("Neue Notiz") }, singleLine = true,
        supportingText = if (!room) { { Text("Mehr passt nicht auf die Uhr. Lösche zuerst etwas.") } }
            else if (text.isNotBlank() && clean != text.trim()) { { Text("Auf der Uhr steht: ${clean.ifEmpty { "nichts" }}") } } else null, isError = !room,
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done), keyboardActions = KeyboardActions(onDone = { add() }))
    Second("Hinzufügen", clean.isNotEmpty() && room, ::add)
    notes.forEachIndexed { i, n ->
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Row(Modifier.weight(1f).heightIn(min = 48.dp).toggleable(n.done, role = Role.Checkbox) { on -> change { all -> all.mapIndexed { k, m -> if (k == i && m == n) m.copy(done = on) else m } } },
                Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
                Checkbox(n.done, null)
                Text(n.text, color = if (n.done) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.onSurface, textDecoration = if (n.done) TextDecoration.LineThrough else null)
            }
            TextButton({ change { all -> all.filterIndexed { k, m -> k != i || m != n } } }, Modifier.heightIn(min = 48.dp).semantics { contentDescription = "${n.text} löschen" }) { Text("Löschen") }
        }
    }
    if (notes.any { it.done }) Second("Erledigte löschen") { change { all -> all.filterNot { it.done } } }
}
