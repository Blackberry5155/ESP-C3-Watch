package io.github.blackberry5155.smartwatch

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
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
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

/** [act] ist im Test null. */
class NavPage(val state: Navigator.State = Navigator.State(), val act: Navigator? = null, val asleep: Boolean = false)

@Composable internal fun NavCard(p: NavPage) = Card {
    Title("Navigation")
    val run = p.state.run
    if (run == null) Small("Ziel suchen, Route rechnen und auf die Uhr schicken. Ganz ohne andere App.")
    else Small("Nach ${run.to.name}" + if (run.eta.isEmpty() || run.action == "arrive") "" else ", Ankunft ${run.eta}")
    Second(if (run == null) "Ziel suchen" else "Navigation öffnen") { p.act?.open() }
}

@Composable internal fun Navigate(p: NavPage, space: PaddingValues, open: Boolean = true) {
    val s = p.state
    BackHandler(open) { p.act?.back() }
    Column(Modifier.padding(space).imePadding().fillMaxSize()) {
        Row(Modifier.fillMaxWidth().padding(end = 16.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton({ p.act?.back() }, Modifier.size(56.dp)) { Icon(painterResource(R.drawable.ic_back), "Zurück") }
            Text(s.chosen?.name ?: "Navigation", Modifier.weight(1f).semantics { heading() }, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleLarge)
        }
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(start = 16.dp, end = 16.dp, bottom = 16.dp), Arrangement.spacedBy(12.dp)) {
            Appear(s.run) { Running(it, p) }
            Swap(s, { it.chosen }, space = 12) { now -> if (now.chosen != null) Chosen(now.chosen, now, p) else Finding(now, p) }
        }
    }
}
@Composable private fun Running(r: Navigator.Run, p: NavPage) = Card {
    if (r.distance.isNotEmpty()) Text("In ${r.distance}", color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.headlineSmall)
    Text(r.text, Modifier.semantics { liveRegion = LiveRegionMode.Polite }, style = MaterialTheme.typography.titleMedium)
    Small(if (r.action == "arrive" && r.distance.isEmpty()) r.to.name else "${r.by.title} nach ${r.to.name}. Ankunft ${r.eta}.")
    if (p.asleep) Small("Die Uhr schläft. Drücke ihre BOOT-Taste, dann zeigt sie den Weg.")
    Second("Navigation beenden") { p.act?.stop() }
}
@Composable private fun Busy(s: Navigator.State, p: NavPage) {
    if (s.busy != null) {
        Text(s.busy, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
        LinearProgressIndicator(Modifier.fillMaxWidth())
        TextButton({ p.act?.cancel() }, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
    }
    if (s.error != null) Box(Modifier.semantics { liveRegion = LiveRegionMode.Polite }) { Small(s.error, MaterialTheme.colorScheme.error) }
}
@Composable private fun Finding(s: Navigator.State, p: NavPage) {
    var text by rememberSaveable { mutableStateOf("") }
    val focus = LocalFocusManager.current
    fun start() { focus.clearFocus(); p.act?.search(text) }
    Card {
        OutlinedTextField(text, { text = it.take(200) }, Modifier.fillMaxWidth(), label = { Text("Ort oder Adresse") }, singleLine = true,
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search), keyboardActions = KeyboardActions(onSearch = { start() }))
        Big("Suchen", text.isNotBlank() && s.busy == null) { start() }
        Busy(s, p)
    }
    if (s.found != null) Card {
        Title("Treffer")
        if (s.found.isEmpty()) Small(if (s.offline) "Nichts gefunden. Ohne Internet kennt die App nur Strassen, Orte und Läden aus der gespeicherten Karte, keine Hausnummern." else "Nichts gefunden.")
        Places(s.found, s, p)
    } else {
        if (s.saved.isNotEmpty()) Card { Title("Gespeicherte Ziele"); Places(s.saved, s, p) }
        if (s.recent.isNotEmpty()) Card {
            Title("Zuletzt")
            Places(s.recent, s, p)
            TextButton({ p.act?.clearRecent() }, Modifier.heightIn(min = 48.dp)) { Text("Verlauf löschen") }
        }
        Options(s, p)
    }
}
@Composable private fun Places(all: List<Place>, s: Navigator.State, p: NavPage) = Column {
    for (place in all) Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).clickable { p.act?.choose(place) }.heightIn(min = 56.dp).padding(vertical = 6.dp), Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(place.name, maxLines = 2, overflow = TextOverflow.Ellipsis)
            if (place.detail.isNotEmpty()) Small(place.detail)
        }
        if (s.found != null && s.saved.any { it.same(place) }) Small("Gespeichert", MaterialTheme.colorScheme.primary)
    }
}
@Composable private fun Chosen(place: Place, s: Navigator.State, p: NavPage) {
    val known = s.saved.any { it.same(place) }
    Card {
        if (place.detail.isNotEmpty()) Small(place.detail)
        for (by in Travel.entries) Big(when (by) { Travel.CAR -> "Mit dem Auto"; Travel.BIKE -> "Mit dem Fahrrad"; Travel.FOOT -> "Zu Fuss" }, s.busy == null) { p.act?.go(place, by) }
        Busy(s, p)
    }
    Card {
        Toggle("Ziel speichern", known) { p.act?.star(place, it) }
        Small("Gespeicherte Ziele stehen auch an der Uhr unter „Meine Ziele“.")
    }
    Region("Umgebung des Ziels für unterwegs speichern", s, p, place)
}
@Composable private fun Options(s: Navigator.State, p: NavPage) {
    Card {
        Title("Einstellungen")
        Toggle("Abbiegungen ansagen", s.speak) { p.act?.setSpeak(it) }
        Small("Das Handy spricht, auch über Kopfhörer oder Auto. Die Uhr vibriert und zeigt den Pfeil.")
        Toggle("Nur ohne Internet", s.offline) { p.act?.setOffline(it) }
        Small(if (s.offline) "Suche und Route kommen nur aus der gespeicherten Karte. Niemand erfährt dein Ziel."
            else "Suchtext, Start und Ziel gehen an freie Dienste von OpenStreetMap. Ohne Empfang rechnet das Handy mit der gespeicherten Karte.")
    }
    Region("Karte für unterwegs", s, p, null)
}
@Composable private fun Region(title: String, s: Navigator.State, p: NavPage, around: Place?) = Card {
    Title(title)
    val l = s.loading
    if (l != null) {
        Box(Modifier.semantics { liveRegion = LiveRegionMode.Polite }) { Small(l.note) }
        Bar(if (l.all == 0) null else l.done.toFloat() / l.all)
        Second("Abbrechen") { p.act?.stopLoading() }
        return@Card
    }
    Small((if (around == null) "Damit geht die Navigation auch ohne Empfang. Gespeichert werden die Strassen um deinen Standort. " else "") + "Am besten im WLAN, es dauert einige Minuten.")
    Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp)) {
        for (km in listOf(10, 20, 40)) FilledTonalButton({ p.act?.load(around, km) }, Modifier.weight(1f).heightIn(min = 52.dp), contentPadding = PaddingValues(4.dp)) { Text("$km km") }
    }
    s.regionNote?.let { Small(it) }
    if (around == null && s.cells > 0) {
        var sure by remember { mutableStateOf(false) }
        Small("Gespeichert: ${s.cells} ${if (s.cells == 1) "Feld" else "Felder"} zu 11 km, ${WatchFile.size(s.bytes)}")
        TextButton({ sure = true }, Modifier.heightIn(min = 48.dp)) { Text("Gespeicherte Karte löschen", color = MaterialTheme.colorScheme.error) }
        if (sure) AlertDialog({ sure = false }, title = { Text("Karte löschen?") }, text = { Text("Danach geht die Navigation nur noch mit Internet, bis du wieder eine Umgebung lädst.") },
            confirmButton = { TextButton({ sure = false; p.act?.clearRegion() }) { Text("Löschen", color = MaterialTheme.colorScheme.error) } }, dismissButton = { TextButton({ sure = false }) { Text("Behalten") } })
    }
    Small("Karte: © OpenStreetMap-Mitwirkende")
}
