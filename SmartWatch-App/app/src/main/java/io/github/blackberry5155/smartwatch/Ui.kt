package io.github.blackberry5155.smartwatch

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.time.LocalDate
import java.time.format.DateTimeFormatter
import java.time.format.TextStyle
import java.util.Locale

private val Dark = darkColorScheme(
    primary = Color(0xFF5ED18A), onPrimary = Color(0xFF00391B), primaryContainer = Color(0xFF1E3B2A), onPrimaryContainer = Color(0xFFBFF0D0), secondary = Color(0xFF9FD3B2), secondaryContainer = Color(0xFF1E3B2A), onSecondaryContainer = Color(0xFFBFF0D0),
    background = Color(0xFF0E1012), surface = Color(0xFF0E1012), onBackground = Color(0xFFE6E8EA), onSurface = Color(0xFFE6E8EA),
    surfaceContainer = Color(0xFF181B1E), surfaceContainerHigh = Color(0xFF22262A), surfaceContainerHighest = Color(0xFF2C3136),
    onSurfaceVariant = Color(0xFFA9B0B6), outline = Color(0xFF6B737A), outlineVariant = Color(0xFF2C3136), error = Color(0xFFFF9A8C), onError = Color(0xFF4A0D06)
)
private val Light = lightColorScheme(
    primary = Color(0xFF14713A), onPrimary = Color.White, primaryContainer = Color(0xFFCDEBD7), onPrimaryContainer = Color(0xFF0B3D20), secondary = Color(0xFF2F6B47), secondaryContainer = Color(0xFFCDEBD7), onSecondaryContainer = Color(0xFF0B3D20),
    background = Color(0xFFF4F6F5), surface = Color(0xFFF4F6F5), onBackground = Color(0xFF16191B), onSurface = Color(0xFF16191B),
    surfaceContainer = Color.White, surfaceContainerHigh = Color(0xFFEAEEEC), surfaceContainerHighest = Color(0xFFDDE3E0),
    onSurfaceVariant = Color(0xFF4D565C), outline = Color(0xFF7A848A), outlineVariant = Color(0xFFD5DBD8), error = Color(0xFFB3261E), onError = Color.White
)
@Composable fun SmartWatchTheme(dark: Boolean = isSystemInDarkTheme(), content: @Composable () -> Unit) =
    MaterialTheme(if (dark) Dark else Light, content = content)

data class AppSwitch(val pkg: String, val name: String, val on: Boolean)
class WatchPage(
    val watch: WatchState, val steps: List<Step>, val found: List<Found>?, val outbox: List<Outbox.Item>, val gadgetbridge: Boolean,
    val search: () -> Unit, val stopSearch: () -> Unit, val pick: (String) -> Unit, val find: (Boolean) -> Unit, val remove: (Long) -> Unit, val pair: () -> Unit, val lock: LockPage = LockPage(), val goal: Int = 10000, val files: FilesPage = FilesPage(), val nav: NavPage = NavPage()
)
class UpdatePage(
    val watch: WatchState, val state: Firmware.State, val releases: Result<List<Firmware.Release>>?,
    val branches: List<Firmware.Release>, val branch: String, val setBranch: (String) -> Unit, val reload: () -> Unit,
    val install: (Firmware.Release) -> Unit, val pickFile: () -> Unit, val cancel: () -> Unit, val close: () -> Unit, val app: AppPage
)
class AppPage(
    val version: String, val state: Firmware.State, val releases: List<Firmware.Release>?,
    val install: (Firmware.Release) -> Unit, val cancel: () -> Unit, val close: () -> Unit
)
class SpeechCard(val state: Firmware.State = Firmware.State.Idle, val load: () -> Unit = {}, val close: () -> Unit = {}, val settings: () -> Unit = {})
class SettingsPage(
    val watch: WatchState, val steps: List<Step>, val apps: List<AppSwitch>, val enable: (String, Boolean) -> Unit, val quiet: Boolean,
    val setQuiet: (Boolean) -> Unit, val speech: SpeechCard, val shareLog: () -> Unit, val forget: () -> Unit, val appInfo: () -> Unit, val backup: BackupPage = BackupPage()
)
/** [found]: gelesene Datei, die noch bestätigt werden muss. */
class BackupPage(val found: Backup.Content? = null, val busy: Boolean = false, val save: () -> Unit = {}, val open: () -> Unit = {}, val apply: () -> Unit = {}, val cancel: () -> Unit = {})

@Composable
fun Main(watch: WatchPage, look: LookPage, update: UpdatePage, settings: SettingsPage, start: Int = Tab.WATCH) {
    var tab by rememberSaveable { mutableIntStateOf(start) }
    val tick = rememberTick()
    fun go(to: Int) { tab = to }
    Scaffold(
        bottomBar = {
            // Fünf Namen nebeneinander: Bei grosser Schrift wachsen sie nur wenig mit
            val small = with(LocalDensity.current) { 11.dp.toSp() * fontScale.coerceIn(0.9f, 1.05f) }
            NavigationBar(containerColor = MaterialTheme.colorScheme.surfaceContainer) {
                listOf("Uhr" to R.drawable.ic_watch, "Apps" to R.drawable.ic_apps, "Anpassen" to R.drawable.ic_brush, "Update" to R.drawable.ic_download, "Einstellungen" to R.drawable.ic_settings).forEachIndexed { i, (name, icon) ->
                    NavigationBarItem(tab == i, { if (tab != i) tick(); tab = i }, { Icon(painterResource(icon), null) }, label = { Text(name, maxLines = 1, softWrap = false, fontSize = small, letterSpacing = 0.sp) })
                }
            }
        }
    ) { space ->
        // Dateien und Navigation liegen eine Ebene tiefer, die Seiten der Leiste nebeneinander
        val place = Level(tab, watch.files.takeIf { tab == Tab.WATCH && it.state.shown }, watch.nav.takeIf { tab == Tab.WATCH && it.state.shown })
        AnimatedContent(place, Modifier.fillMaxSize(), { turn(targetState.order.compareTo(initialState.order)) }, label = "seite", contentKey = { it.order }) { (tab, files, nav) ->
            if (nav != null) Navigate(nav, space, place.nav != null) else if (files != null) Files(files, space, place.files != null) else when (tab) {
                Tab.APPS -> Store(look, space) { go(Tab.UPDATE) }
                Tab.LOOK -> Customize(look, space) { go(Tab.UPDATE) }      // die Vorschau bleibt beim Scrollen stehen
                else -> Column(Modifier.padding(space).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    when (tab) { Tab.WATCH -> Watch(watch, { go(Tab.UPDATE) }) { go(Tab.SETTINGS) }; Tab.UPDATE -> Update(update); else -> Settings(settings) }
                }
            }
        }
    }
}
private data class Level(val tab: Int, val files: FilesPage?, val nav: NavPage?) { val order get() = tab * 3 + if (nav != null) 2 else if (files != null) 1 else 0 }
/** Reihenfolge der Leiste unten. */
internal object Tab { const val WATCH = 0; const val APPS = 1; const val LOOK = 2; const val UPDATE = 3; const val SETTINGS = 4 }

@Composable internal fun Card(content: @Composable ColumnScope.() -> Unit) =
    Surface(Modifier.fillMaxWidth(), RoundedCornerShape(16.dp), MaterialTheme.colorScheme.surfaceContainer) {
        Column(Modifier.animateContentSize(soft()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp), content = content)
    }
@Composable internal fun Title(text: String) = Text(text, Modifier.semantics { heading() }, style = MaterialTheme.typography.titleMedium)
@Composable internal fun Small(text: String, color: Color = MaterialTheme.colorScheme.onSurfaceVariant) = Text(text, color = color, style = MaterialTheme.typography.bodyMedium)
@Composable internal fun Big(text: String, enabled: Boolean = true, click: () -> Unit) {
    val touch = remember { MutableInteractionSource() }
    Button(click, Modifier.fillMaxWidth().heightIn(min = 52.dp).yields(touch), enabled, interactionSource = touch) { Text(text) }
}
@Composable internal fun Second(text: String, enabled: Boolean = true, click: () -> Unit) {
    val touch = remember { MutableInteractionSource() }
    FilledTonalButton(click, Modifier.fillMaxWidth().heightIn(min = 52.dp).yields(touch), enabled, interactionSource = touch) { Text(text) }
}

@Composable private fun Watch(p: WatchPage, openUpdate: () -> Unit, openSettings: () -> Unit) =
    Swap(p, { it.watch.address == null }, space = 12) { if (it.watch.address == null) Search(it) else Known(it, openUpdate, openSettings) }
@Composable private fun Known(p: WatchPage, openUpdate: () -> Unit, openSettings: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    Appear(p.takeIf { it.watch.trust != Trust.OK }) { Pairing(it) }
    Card {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            val dot by animateColorAsState(if (p.watch.awake) colors.primary else colors.outline, soft(400), label = "punkt")
            Box(Modifier.size(10.dp).background(dot, CircleShape))
            Swap(when { p.watch.awake -> "Verbunden"; p.watch.asleep -> "Uhr schläft"; else -> "Nicht verbunden" }, { it }) { Text(it, style = MaterialTheme.typography.headlineSmall) }
        }
        if (p.watch.awake) Small(listOfNotNull(if (p.watch.battery >= 0) "Akku ${p.watch.battery} %" else null,
            p.watch.firmware?.let { if (it.isEmpty()) "Alte Firmware" else "Firmware $it" }).joinToString(", "))
        else if (p.watch.asleep) Small("Sie schaut alle ${p.watch.nap} Minuten nach Nachrichten, Anrufe wecken sie. BOOT-Taste drücken, dann verbindet sie sich.")
        else Small("Die App verbindet sich von selbst, sobald die Uhr in der Nähe und eingeschaltet ist.")
        if (p.watch.awake && p.watch.firmware?.isEmpty() == true) Small("Bitte zuerst die Uhr aktualisieren (Seite Update). Vorher gehen neue Nachrichten und Gemini nicht.", colors.error)
        if (!p.watch.awake && !p.watch.asleep && p.gadgetbridge) Small("Gadgetbridge ist noch installiert. Trenne dort die Uhr oder entferne die App, sonst hält sie die Verbindung fest.", colors.error)
        if (p.watch.awake) Second(if (p.watch.finding) "Suche beenden" else "Uhr suchen") { p.find(!p.watch.finding) }
    }
    Appear(p.steps.filter { !it.done }.takeIf { it.isNotEmpty() }) { missing ->
        Card {
            Title(if (missing.size == 1) "Eine Freigabe fehlt noch" else "${missing.size} Freigaben fehlen noch")
            Small(missing.joinToString(", ") { it.title })
            Big("Freigaben öffnen", click = openSettings)
        }
    }
    if (p.watch.new && p.watch.trust == Trust.OK) Lock(p.lock, p.watch.awake)
    NavCard(p.nav)
    if (p.watch.trust == Trust.OK) FilesCard(p.files, p.watch, openUpdate)
    StepsCard(p.watch.steps, p.goal)
    BatteryCard(p.watch.charges)
    Card {
        Title("Nachrichten von der Uhr")
        if (p.outbox.isEmpty()) Small("Was du an der Uhr schreibst, steht hier mit dem aktuellen Stand.")
        p.outbox.forEachIndexed { i, item ->
            if (i > 0) HorizontalDivider(color = colors.outlineVariant)
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f).padding(vertical = 4.dp)) {
                    Text("${item.name}, ${item.app.title}", maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(item.text, maxLines = 2, overflow = TextOverflow.Ellipsis, color = colors.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
                    Text(item.note.ifEmpty { "wird gesendet..." }, style = MaterialTheme.typography.bodyMedium,
                        color = if (item.status == Outbox.Status.FAILED) colors.error else if (item.status == Outbox.Status.SENT) colors.primary else colors.onSurface)
                }
                if (item.status != Outbox.Status.SENDING) TextButton({ p.remove(item.id) }, Modifier.heightIn(min = 48.dp)) { Text("Löschen") }
            }
        }
    }
}

@Composable private fun Pairing(p: WatchPage) = Card {
    val error = MaterialTheme.colorScheme.error
    val steps = "Öffne an der Uhr „Mehr“, dann „Handy koppeln“. Tippe danach hier auf Koppeln und gib den Code ein, den die Uhr zeigt."
    when (p.watch.trust) {
        Trust.OLD -> {
            Title("Verbindung ist ungeschützt")
            Small("Die Firmware der Uhr ist älter als 2.2.0. Wer in der Nähe ist, könnte mitlesen. Aktualisiere die Uhr auf der Seite Update.", error)
        }
        Trust.CODE -> {
            Title("Koppeln")
            Small("Android fragt gleich nach einem Code. Gib die 6 Ziffern von der Uhr ein, innert 30 Sekunden. Kommt keine Frage, schau in die Benachrichtigungen.")
            LinearProgressIndicator(Modifier.fillMaxWidth())
        }
        Trust.PAIR -> { Title("Uhr koppeln"); Small(steps); Big("Koppeln", click = p.pair) }
        Trust.FAILED -> {
            Title("Koppeln hat nicht geklappt")
            Small(steps)
            Small("Klappt es wieder nicht: Entferne „Bangle.js“ in den Bluetooth-Einstellungen von Android und versuche es noch einmal.")
            Big("Nochmal koppeln", click = p.pair)
        }
        else -> {
            Title("Die Uhr weist sich nicht aus")
            Small("Die App sendet darum nichts. Das passiert, wenn die Kopplung an der Uhr gelöscht oder eine ältere Firmware aufgespielt wurde. Es könnte auch ein fremdes Gerät sein, das sich als deine Uhr ausgibt.", error)
            Small("Ist es deine Uhr? $steps")
            Big("Neu koppeln", click = p.pair)
        }
    }
}

@Composable private fun Search(p: WatchPage) = Card {
    Text("Uhr verbinden", Modifier.semantics { heading() }, style = MaterialTheme.typography.headlineSmall)
    if (p.gadgetbridge) Small("Gadgetbridge ist noch installiert. Trenne dort zuerst die Uhr oder entferne die App, sonst taucht die Uhr hier nicht auf.", MaterialTheme.colorScheme.error)
    if (p.found == null) {
        Small("Schalte die Uhr ein und lege sie neben das Handy.")
        Big("Uhr suchen", click = p.search)
        return@Card
    }
    LinearProgressIndicator(Modifier.fillMaxWidth())
    if (p.found.isEmpty()) Small("Suche läuft. Die Uhr heisst Bangle.js und vier Zeichen dahinter.")
    for (w in p.found) Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MaterialTheme.colorScheme.surfaceContainerHigh).clickable { p.pick(w.address) }
            .heightIn(min = 60.dp).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically
    ) {
        Text(w.name, Modifier.weight(1f))
        Text("Verbinden", color = MaterialTheme.colorScheme.primary)
    }
    Second("Abbrechen", click = p.stopSearch)
}

/** Sperre: [wake] ist eine Einstellung der Uhr, der Rest läuft über [WatchLock]. */
class LockPage(val state: WatchLock.State = WatchLock.State(), val wake: Boolean = false, val setPin: (String) -> Unit = {}, val removePin: () -> Unit = {}, val setLost: (Boolean) -> Unit = {}, val setWake: (Boolean) -> Unit = {})

@Composable private fun Lock(p: LockPage, awake: Boolean) = Card {
    var asking by rememberSaveable { mutableStateOf(false) }
    val s = p.state
    Title("Sperre")
    if (!s.pin) {
        Small("Lege eine PIN fest, dann kannst du die Uhr von hier aus sperren.")
        Second("PIN festlegen") { asking = true }
    } else {
        Toggle("Uhr jetzt sperren", s.lost, p.setLost)
        Toggle("Bei jedem Einschalten sperren", p.wake, p.setWake)
        Small("Gesperrt zeigt die Uhr nur Zifferblatt, Licht und ob es Neues gibt. Der Wecker klingelt weiter. Die PIN an der Uhr hebt die Sperre auf.")
        Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween) {
            TextButton({ asking = true }, Modifier.heightIn(min = 48.dp)) { Text("PIN ändern") }
            TextButton(p.removePin, Modifier.heightIn(min = 48.dp)) { Text("PIN entfernen", color = MaterialTheme.colorScheme.error) }
        }
    }
    if (s.waiting) Box(Modifier.semantics { liveRegion = LiveRegionMode.Polite }) { Small(if (awake) "Wird übertragen" else "Gilt, sobald sich die Uhr wieder meldet.") }
    if (asking) PinDialog({ asking = false }) { asking = false; p.setPin(it) }
}
/** Breite von Eingaben in Dialogen. Eine feste Breite, damit das Fenster beim Tippen ruhig bleibt; auf schmalen Handys wird es weniger. */
internal val DIALOG = 280.dp
@Composable internal fun InputDialog(title: String, fine: Boolean, close: () -> Unit, save: () -> Unit, content: @Composable () -> Unit) = androidx.compose.ui.window.Dialog(close) {
    Surface(shape = RoundedCornerShape(24.dp), color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        Column(Modifier.width(DIALOG + 40.dp).verticalScroll(rememberScrollState()).padding(20.dp), Arrangement.spacedBy(12.dp)) {
            Title(title)
            content()
            Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween) {
                TextButton(close, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
                TextButton(save, Modifier.heightIn(min = 48.dp), fine) { Text("Speichern") }
            }
        }
    }
}
@Composable private fun PinDialog(close: () -> Unit, save: (String) -> Unit) {
    var first by remember { mutableStateOf("") }
    var second by remember { mutableStateOf("") }
    val fine = WatchLock.valid(first) && first == second
    @Composable fun field(text: String, label: String, last: Boolean, wrong: Boolean, set: (String) -> Unit) = OutlinedTextField(text, { set(it.filter { c -> c in '0'..'9' }.take(WatchLock.LENGTH.last)) }, Modifier.fillMaxWidth(),
        label = { Text(label) }, singleLine = true, isError = wrong, visualTransformation = androidx.compose.ui.text.input.PasswordVisualTransformation(),
        keyboardOptions = androidx.compose.foundation.text.KeyboardOptions(keyboardType = androidx.compose.ui.text.input.KeyboardType.NumberPassword,
            imeAction = if (last) androidx.compose.ui.text.input.ImeAction.Done else androidx.compose.ui.text.input.ImeAction.Next))
    InputDialog("PIN für die Uhr", fine, close, { save(first) }) {
        Small("${WatchLock.LENGTH.first} bis ${WatchLock.LENGTH.last} Ziffern. Vergessen? Dann legst du hier einfach eine neue fest.")
        field(first, "PIN", false, false) { first = it }
        field(second, "PIN wiederholen", true, second.length >= first.length && second != first) { second = it }
    }
}

@Composable private fun Update(p: UpdatePage) {
    val installed = p.watch.firmware
    val state = p.state
    var older by rememberSaveable { mutableStateOf(false) }
    if (p.app.state is Firmware.State.Busy) return PhoneApp(p.app)      // immer nur ein Update aufs Mal
    Card {
        Text("Software der Uhr", Modifier.semantics { heading() }, style = MaterialTheme.typography.headlineSmall)
        Small(when { p.watch.asleep -> "Die Uhr schläft. Bitte zuerst ihre BOOT-Taste drücken."; !p.watch.awake -> "Die Uhr ist nicht verbunden."; installed.isNullOrEmpty() -> "Installiert: ältere Version"; else -> "Installiert: $installed" })
        Swap(state, { it::class }) { state -> when (state) {
            is Firmware.State.Busy -> {
                Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
                Bar(state.progress)
                if (state.progress != null) Small("${(state.progress * 100).toInt()} %")
                Small("Lass das Handy neben der Uhr liegen.")
                Second("Abbrechen", click = p.cancel)
            }
            is Firmware.State.Done -> {
                Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite }, color = if (state.ok) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error)
                Second("Weiter", click = p.close)
            }
            else -> {
                val all = p.releases?.getOrNull()
                val newest = all?.firstOrNull()
                val test = p.branches.firstOrNull { it.branch == p.branch }
                if (all != null) BranchChoice(p)
                when {
                    p.releases == null -> { Small("Suche die neuste Version auf GitHub"); LinearProgressIndicator(Modifier.fillMaxWidth()) }
                    all == null -> { Small("GitHub ist gerade nicht erreichbar.", MaterialTheme.colorScheme.error); Second("Nochmal versuchen", click = p.reload) }
                    p.branch != Firmware.MAIN && test == null -> {
                        Small("Von diesem Branch gibt es keine fertige Firmware. Wähle einen anderen.", MaterialTheme.colorScheme.error)
                        Second("Nochmal suchen", click = p.reload)
                    }
                    test != null -> {
                        Text("Version ${test.version} vom ${test.date}")
                        if (test.notes.isNotEmpty()) Small(test.notes.take(600))
                        Small("Das ist eine Testversion und kann Fehler haben. Zurück geht es unter „Alle Versionen der Uhr“.")
                        Big("Version ${test.version} installieren", p.watch.awake) { p.install(test) }
                        Second("Nochmal suchen", click = p.reload)
                    }
                    newest == null -> { Small("Auf GitHub gibt es noch keine fertige Version."); Second("Nochmal suchen", click = p.reload) }
                    !installed.isNullOrEmpty() && !Protocol.isNewer(newest.version, installed) -> {
                        Text("Die Uhr ist aktuell.", color = MaterialTheme.colorScheme.primary)
                        Second("Nochmal suchen", click = p.reload)
                    }
                    else -> {
                        Text("Neu: Version ${newest.version}")
                        if (newest.notes.isNotEmpty()) Small(newest.notes.take(600))
                        Big("Version ${newest.version} installieren", p.watch.awake) { p.install(newest) }
                    }
                }
            }
        } }
    }
    Appear(p.takeIf { state is Firmware.State.Idle }) { Column(verticalArrangement = Arrangement.spacedBy(12.dp)) { Others(it, older) { older = !older } } }
}
/** Alles unter der neusten Version der Uhr; während eines Updates ausgeblendet. */
@Composable private fun Others(p: UpdatePage, older: Boolean, turnOlder: () -> Unit) {
    PhoneApp(p.app)
    Card {
        Title("Eigene Version für die Uhr")
        Small("Eine .bin-Datei vom Handy, zum Beispiel SmartWatch.ino.bin aus Arduino.")
        Second("Datei wählen", p.watch.awake, p.pickFile)
    }
    val all = p.releases?.getOrNull().orEmpty()
    if (all.isNotEmpty()) Card {
        Title("Alle Versionen der Uhr")
        AnimatedVisibility(older, enter = androidx.compose.animation.fadeIn(soft()) + androidx.compose.animation.expandVertically(soft()), exit = androidx.compose.animation.fadeOut(soft(QUICK)) + androidx.compose.animation.shrinkVertically(soft())) {
            Column {
                for (r in all) Row(Modifier.fillMaxWidth().heightIn(min = 56.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) { Text(r.version); Small(r.date) }
                    TextButton({ p.install(r) }, Modifier.heightIn(min = 48.dp), p.watch.awake) { Text("Installieren") }
                }
            }
        }
        Second(if (older) "Ausblenden" else "Anzeigen", click = turnOlder)
    }
}

/** Woher die Firmware kommt: main (fertige Versionen) oder der neuste Stand eines anderen Branches. */
@Composable private fun BranchChoice(p: UpdatePage) {
    var open by rememberSaveable { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().heightIn(min = 56.dp).clip(RoundedCornerShape(12.dp)).clickable(role = Role.Button) { open = true }, verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) { Text("Branch"); Small(p.branch) }
        Text("Ändern", color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.labelLarge)
    }
    if (open) AlertDialog({ open = false }, { TextButton({ open = false }) { Text("Schliessen") } }, title = { Text("Branch wählen") }, text = {
        Column(Modifier.verticalScroll(rememberScrollState())) {
            for ((name, info) in listOf(Firmware.MAIN to "Fertige Versionen") + p.branches.map { it.branch!! to "${it.version} vom ${it.date}" })
                Row(Modifier.fillMaxWidth().heightIn(min = 56.dp).selectable(name == p.branch, role = Role.RadioButton) { p.setBranch(name); open = false },
                    Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
                    RadioButton(name == p.branch, null)
                    Column(Modifier.weight(1f)) { Text(name); Small(info) }
                }
            if (p.branches.isEmpty()) Small("Andere Branches erscheinen hier, sobald GitHub sie gebaut hat.")
        }
    })
}

@Composable private fun PhoneApp(p: AppPage) = Card {
    Title("Handy-App")
    Small("Installiert: ${p.version}")
    Swap(p.state, { it::class }) { state -> when (state) {
        is Firmware.State.Busy -> {
            Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
            Bar(state.progress)
            Small("Nach dem Installieren schliesst sich die App. Öffne sie danach wieder.")
            Second("Abbrechen", click = p.cancel)
        }
        is Firmware.State.Done -> {
            Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite }, color = if (state.ok) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error)
            Second("Weiter", click = p.close)
        }
        else -> {
            val newest = p.releases?.firstOrNull()
            when {
                p.releases == null -> {}                                 // die Karte der Uhr zeigt Suche und Fehler
                newest == null || !Protocol.isNewer(newest.version, p.version) -> Text("Die App ist aktuell.", color = MaterialTheme.colorScheme.primary)
                else -> {
                    Text("Neu: Version ${newest.version}")
                    if (newest.notes.isNotEmpty()) Small(newest.notes.take(600))
                    Big("App ${newest.version} installieren", true) { p.install(newest) }
                }
            }
        }
    } }
}

@Composable private fun Settings(p: SettingsPage) {
    var restricted by rememberSaveable { mutableStateOf(false) }
    Card {
        Title("Freigaben")
        for (s in p.steps) Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f).padding(end = 12.dp)) { Text(s.title); Small(s.why) }
            if (s.done) Text("Erlaubt", color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.labelLarge)
            else FilledTonalButton({ if (s.special) restricted = true; s.act() }, Modifier.heightIn(min = 48.dp)) { Text("Erlauben") }
        }
        if (restricted || p.steps.any { it.special && !it.done }) {
            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
            Small("Der Schalter ist grau oder Android meldet eine eingeschränkte Einstellung? Öffne die App-Info, tippe oben rechts auf die drei Punkte und wähle „Eingeschränkte Einstellungen zulassen“. Der Eintrag erscheint erst, nachdem du den Schalter einmal versucht hast.")
            Second("App-Info öffnen", click = p.appInfo)
        }
    }
    Card {
        Title("Mitteilungen")
        Toggle("„Bitte nicht stören“ beachten", p.quiet, p.setQuiet)
        if (p.apps.isEmpty()) Small("Jede App erscheint hier, sobald sie zum ersten Mal etwas meldet.")
        for (a in p.apps) Toggle(a.name, a.on) { p.enable(a.pkg, it) }
    }
    Restore(p.backup)
    Card {
        Title("Sprache")
        Small("Mit dem Sprachpaket wandelt das Handy deine Aufnahmen auch ohne Internet in Text um.")
        Swap(p.speech.state, { it::class }) { state -> when (state) {
            is Firmware.State.Busy -> {
                Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
                Bar(state.progress)
            }
            is Firmware.State.Done -> {
                Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite }, color = if (state.ok) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error)
                if (!state.ok) Second("Spracheinstellungen öffnen", click = p.speech.settings)
                Second(if (state.ok) "Weiter" else "Noch einmal versuchen", click = if (state.ok) p.speech.close else p.speech.load)
            }
            else -> Second("Deutsch herunterladen", click = p.speech.load)
        } }
    }
    Card {
        Title("Hilfe")
        Small("Das Protokoll enthält keine Namen und keine Nachrichten.")
        Second("Protokoll teilen", click = p.shareLog)
        if (p.watch.address != null) TextButton(p.forget, Modifier.fillMaxWidth().heightIn(min = 48.dp)) { Text("Uhr entfernen", color = MaterialTheme.colorScheme.error) }
        Small("App-Version ${BuildConfig.VERSION_NAME}. Wetter: open-meteo.com")
    }
}
@Composable private fun Restore(p: BackupPage) = Card {
    Title("Sicherung")
    Small("Eine Datei mit Zifferblättern, eigenen Bildern, Apps, Weckern, Timern, Notizen, Antworten, Schritten und Akkuverlauf. Deine Notizen stehen lesbar darin. Nicht dabei sind die PIN, Nachrichten und die Kopplung.")
    if (p.busy) LinearProgressIndicator(Modifier.fillMaxWidth())
    Second("In Datei sichern", !p.busy, p.save)
    Second("Aus Datei wiederherstellen", !p.busy, p.open)
    val c = p.found ?: return@Card
    AlertDialog(p.cancel, { TextButton(p.apply, Modifier.heightIn(min = 48.dp)) { Text("Wiederherstellen") } }, dismissButton = { TextButton(p.cancel, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") } },
        title = { Text("Sicherung vom ${c.date}") }, text = {
            Column(Modifier.verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) {
                Text("Die jetzigen Einstellungen der Uhr werden ersetzt. Schritte und Akkuverlauf kommen dazu.")
                val look = c.look
                if (look == null) Small("Einstellungen der Uhr sind keine darin.")
                else Small("Eigene Zifferblätter: ${look.faces.size}, eigene Bilder: ${c.pictures.size}, Wecker: ${look.alarms.size}, Timer: ${look.timers.size}, Notizen: ${look.notes.size}, Tage mit Schritten: ${c.steps.size}")
            }
        })
}
@Composable internal fun Toggle(name: String, on: Boolean, change: (Boolean) -> Unit) {
    val tick = rememberSwitchTick()
    Row(Modifier.fillMaxWidth().toggleable(on, role = Role.Switch) { tick(it); change(it) }.heightIn(min = 52.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.weight(1f).padding(end = 12.dp))
        Switch(on, null)
    }
}
