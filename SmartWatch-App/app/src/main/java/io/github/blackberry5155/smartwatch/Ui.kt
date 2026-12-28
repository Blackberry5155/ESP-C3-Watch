package io.github.blackberry5155.smartwatch

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
    val search: () -> Unit, val stopSearch: () -> Unit, val pick: (String) -> Unit, val find: (Boolean) -> Unit, val remove: (Long) -> Unit, val pair: () -> Unit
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
class SettingsPage(
    val watch: WatchState, val steps: List<Step>, val apps: List<AppSwitch>, val enable: (String, Boolean) -> Unit, val quiet: Boolean,
    val setQuiet: (Boolean) -> Unit, val speech: () -> Unit, val shareLog: () -> Unit, val forget: () -> Unit, val appInfo: () -> Unit
)

@Composable
fun Main(watch: WatchPage, look: LookPage, update: UpdatePage, settings: SettingsPage, start: Int = Tab.WATCH) {
    var tab by rememberSaveable { mutableIntStateOf(start) }
    Scaffold(
        bottomBar = {
            // Fünf Namen nebeneinander: Bei grosser Schrift wachsen sie nur wenig mit
            val small = with(LocalDensity.current) { 11.dp.toSp() * fontScale.coerceIn(0.9f, 1.05f) }
            NavigationBar(containerColor = MaterialTheme.colorScheme.surfaceContainer) {
                listOf("Uhr" to R.drawable.ic_watch, "Apps" to R.drawable.ic_apps, "Anpassen" to R.drawable.ic_brush, "Update" to R.drawable.ic_download, "Einstellungen" to R.drawable.ic_settings).forEachIndexed { i, (name, icon) ->
                    NavigationBarItem(tab == i, { tab = i }, { Icon(painterResource(icon), null) }, label = { Text(name, maxLines = 1, softWrap = false, fontSize = small, letterSpacing = 0.sp) })
                }
            }
        }
    ) { space ->
        key(tab) {
            when (tab) {
                Tab.APPS -> Store(look, space) { tab = Tab.UPDATE }
                Tab.LOOK -> Customize(look, space) { tab = Tab.UPDATE }      // die Vorschau bleibt beim Scrollen stehen
                else -> Column(Modifier.padding(space).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    when (tab) { Tab.WATCH -> Watch(watch) { tab = Tab.SETTINGS }; Tab.UPDATE -> Update(update); else -> Settings(settings) }
                }
            }
        }
    }
}
/** Reihenfolge der Leiste unten. */
internal object Tab { const val WATCH = 0; const val APPS = 1; const val LOOK = 2; const val UPDATE = 3; const val SETTINGS = 4 }

@Composable internal fun Card(content: @Composable ColumnScope.() -> Unit) =
    Surface(Modifier.fillMaxWidth(), RoundedCornerShape(16.dp), MaterialTheme.colorScheme.surfaceContainer) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp), content = content)
    }
@Composable internal fun Title(text: String) = Text(text, Modifier.semantics { heading() }, style = MaterialTheme.typography.titleMedium)
@Composable internal fun Small(text: String, color: Color = MaterialTheme.colorScheme.onSurfaceVariant) = Text(text, color = color, style = MaterialTheme.typography.bodyMedium)
@Composable internal fun Big(text: String, enabled: Boolean = true, click: () -> Unit) = Button(click, Modifier.fillMaxWidth().heightIn(min = 52.dp), enabled) { Text(text) }
@Composable internal fun Second(text: String, enabled: Boolean = true, click: () -> Unit) = FilledTonalButton(click, Modifier.fillMaxWidth().heightIn(min = 52.dp), enabled) { Text(text) }

@Composable private fun Watch(p: WatchPage, openSettings: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    if (p.watch.address == null) return Search(p)
    if (p.watch.trust != Trust.OK) Pairing(p)
    Card {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(Modifier.size(10.dp).background(if (p.watch.awake) colors.primary else colors.outline, CircleShape))
            Text(when { p.watch.awake -> "Verbunden"; p.watch.asleep -> "Uhr schläft"; else -> "Nicht verbunden" }, style = MaterialTheme.typography.headlineSmall)
        }
        if (p.watch.awake) Small(listOfNotNull(if (p.watch.battery >= 0) "Akku ${p.watch.battery} %" else null,
            p.watch.firmware?.let { if (it.isEmpty()) "Alte Firmware" else "Firmware $it" }).joinToString(", "))
        else if (p.watch.asleep) Small("Sie schaut alle 5 Minuten nach Nachrichten, Anrufe wecken sie. BOOT-Taste drücken, dann verbindet sie sich.")
        else Small("Die App verbindet sich von selbst, sobald die Uhr in der Nähe und eingeschaltet ist.")
        if (p.watch.awake && p.watch.firmware?.isEmpty() == true) Small("Bitte zuerst die Uhr aktualisieren (Seite Update). Vorher gehen neue Nachrichten und Gemini nicht.", colors.error)
        if (!p.watch.awake && !p.watch.asleep && p.gadgetbridge) Small("Gadgetbridge ist noch installiert. Trenne dort die Uhr oder entferne die App, sonst hält sie die Verbindung fest.", colors.error)
        if (p.watch.awake) Second(if (p.watch.finding) "Suche beenden" else "Uhr suchen") { p.find(!p.watch.finding) }
    }
    val missing = p.steps.count { !it.done }
    if (missing > 0) Card {
        Title(if (missing == 1) "Eine Freigabe fehlt noch" else "$missing Freigaben fehlen noch")
        Small(p.steps.filter { !it.done }.joinToString(", ") { it.title })
        Big("Freigaben öffnen", click = openSettings)
    }
    Card { Steps(p.watch.steps) }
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

@Composable private fun Steps(all: Map<String, Int>, today: LocalDate = LocalDate.now()) {
    val colors = MaterialTheme.colorScheme
    val days = (6L downTo 0).map { today.minusDays(it) }
    val counts = days.map { all[it.format(DateTimeFormatter.BASIC_ISO_DATE)] ?: 0 }
    val top = maxOf(counts.max(), 1)
    Title("Schritte")
    Text("%,d".format(Locale.GERMAN, counts.last()), style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.SemiBold)
    if (all.isEmpty()) return Small("Kommen von der Uhr, sobald sie verbunden ist.")
    Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp), Alignment.Bottom) {
        days.forEachIndexed { i, day ->
            val name = day.dayOfWeek.getDisplayName(TextStyle.SHORT, Locale.GERMAN)
            Column(Modifier.weight(1f).semantics(mergeDescendants = true) { contentDescription = "$name: ${counts[i]} Schritte" },
                horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(if (counts[i] >= 1000) "%.1fk".format(Locale.GERMAN, counts[i] / 1000f) else "${counts[i]}", Modifier.clearAndSetSemantics { },
                    color = colors.onSurfaceVariant, style = MaterialTheme.typography.labelMedium, maxLines = 1)
                Box(Modifier.fillMaxWidth().height((72f * counts[i] / top).dp.coerceAtLeast(3.dp)).clip(RoundedCornerShape(4.dp))
                    .background(if (i == 6) colors.primary else colors.surfaceContainerHighest))
                Text(name, Modifier.clearAndSetSemantics { }, color = colors.onSurfaceVariant, style = MaterialTheme.typography.labelMedium)
            }
        }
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
        when (state) {
            is Firmware.State.Busy -> {
                Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
                if (state.progress == null) LinearProgressIndicator(Modifier.fillMaxWidth())
                else {
                    LinearProgressIndicator({ state.progress }, Modifier.fillMaxWidth())
                    Small("${(state.progress * 100).toInt()} %")
                }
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
        }
    }
    if (state !is Firmware.State.Idle) return
    PhoneApp(p.app)
    Card {
        Title("Eigene Version für die Uhr")
        Small("Eine .bin-Datei vom Handy, zum Beispiel SmartWatch.ino.bin aus Arduino.")
        Second("Datei wählen", p.watch.awake, p.pickFile)
    }
    val all = p.releases?.getOrNull().orEmpty()
    if (all.isNotEmpty()) Card {
        Title("Alle Versionen der Uhr")
        AnimatedVisibility(older) {
            Column {
                for (r in all) Row(Modifier.fillMaxWidth().heightIn(min = 56.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) { Text(r.version); Small(r.date) }
                    TextButton({ p.install(r) }, Modifier.heightIn(min = 48.dp), p.watch.awake) { Text("Installieren") }
                }
            }
        }
        Second(if (older) "Ausblenden" else "Anzeigen") { older = !older }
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
    when (val state = p.state) {
        is Firmware.State.Busy -> {
            Text(state.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
            if (state.progress == null) LinearProgressIndicator(Modifier.fillMaxWidth())
            else LinearProgressIndicator({ state.progress }, Modifier.fillMaxWidth())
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
    }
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
    Card {
        Title("Sprache")
        Small("Mit dem Sprachpaket wandelt das Handy deine Aufnahmen auch ohne Internet in Text um.")
        Second("Deutsch herunterladen", click = p.speech)
    }
    Card {
        Title("Hilfe")
        Small("Das Protokoll enthält keine Namen und keine Nachrichten.")
        Second("Protokoll teilen", click = p.shareLog)
        if (p.watch.address != null) TextButton(p.forget, Modifier.fillMaxWidth().heightIn(min = 48.dp)) { Text("Uhr entfernen", color = MaterialTheme.colorScheme.error) }
        Small("App-Version ${BuildConfig.VERSION_NAME}. Wetter: open-meteo.com")
    }
}
@Composable internal fun Toggle(name: String, on: Boolean, change: (Boolean) -> Unit) =
    Row(Modifier.fillMaxWidth().toggleable(on, role = Role.Switch, onValueChange = change).heightIn(min = 52.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.weight(1f).padding(end = 12.dp))
        Switch(on, null)
    }
