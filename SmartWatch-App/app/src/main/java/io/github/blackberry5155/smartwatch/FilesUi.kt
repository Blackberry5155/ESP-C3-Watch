package io.github.blackberry5155.smartwatch

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.foundation.Image
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

/** Dateien auf der SD-Karte der Uhr. [act] ist im Test null. */
class FilesPage(val state: WatchFiles.State = WatchFiles.State(), val music: Player.State? = null, val pick: () -> Unit = {}, val toggle: () -> Unit = {}, val stop: () -> Unit = {}, val act: WatchFiles? = null)

@Composable internal fun FilesCard(p: FilesPage, watch: WatchState, openUpdate: () -> Unit) = Card {
    Title("Dateien auf der Uhr")
    if (watch.firmware?.let { it.isEmpty() || Protocol.isNewer(WatchFiles.FIRMWARE, it) } == true) {
        Small("Die SD-Karte ansehen geht ab Firmware ${WatchFiles.FIRMWARE}.")
        Second("Uhr aktualisieren", click = openUpdate)
        return@Card
    }
    Small("Bilder, Texte und Musik auf der SD-Karte ansehen, abspielen, kopieren und löschen.")
    Working(p)
    Playing(p)
    Second("SD-Karte öffnen", watch.awake) { p.act?.open() }
}
@Composable private fun Working(p: FilesPage) {
    val w = p.state.work ?: return
    Column(Modifier.fillMaxWidth(), Arrangement.spacedBy(4.dp)) {
        Text(w.name, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Bar(w.progress)
        Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween, Alignment.CenterVertically) {
            Box(Modifier.weight(1f)) { Small(w.text + if (w.progress == null) "" else ", ${(w.progress * 100).toInt()} %") }
            TextButton({ p.act?.cancel() }, Modifier.heightIn(min = 48.dp)) { Text("Abbrechen") }
        }
    }
}
@Composable private fun Playing(p: FilesPage) {
    val m = p.music ?: return
    Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(4.dp), Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) { Text(m.title, maxLines = 1, overflow = TextOverflow.Ellipsis); Small(if (m.playing) "Spielt am Handy" else "Pause") }
        IconButton(p.toggle, Modifier.size(48.dp)) { Icon(painterResource(if (m.playing) R.drawable.ic_pause else R.drawable.ic_play), if (m.playing) "Pause" else "Weiter") }
        IconButton(p.stop, Modifier.size(48.dp)) { Icon(painterResource(R.drawable.ic_remove), "Musik beenden") }
    }
}

private val WatchFiles.State.place get() = file?.path ?: "$folder/"
private val WatchFiles.State.depth get() = (if (folder == "/") 0 else folder.count { it == '/' }) + if (file != null) 1 else 0
@Composable internal fun Files(p: FilesPage, space: PaddingValues, open: Boolean = true) {
    val s = p.state
    var doomed by remember { mutableStateOf<WatchFile?>(null) }
    BackHandler(open) { p.act?.back() }                                    // nicht mehr, während die Seite weggleitet
    val places = rememberSaveableStateHolder()                             // zurück in einem Ordner: an derselben Stelle
    Column(Modifier.padding(space).fillMaxSize()) {
        Row(Modifier.fillMaxWidth().padding(end = 16.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton({ p.act?.back() }, Modifier.size(56.dp)) { Icon(painterResource(R.drawable.ic_back), "Zurück") }
            Text(s.file?.name ?: if (s.folder == "/") "SD-Karte der Uhr" else s.folder.substringAfterLast('/'), Modifier.weight(1f).semantics { heading() },
                maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleLarge)
        }
        Appear(p.takeIf { it.state.work != null || it.music != null }) { Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 12.dp)) { Card { Working(it); Playing(it) } } }
        AnimatedContent(p, Modifier.weight(1f), { turn(targetState.state.depth.compareTo(initialState.state.depth)) }, label = "ordner", contentKey = { it.state.place }) { one ->
            places.SaveableStateProvider(one.state.place) {
                LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 16.dp)) {
                    val file = one.state.file
                    if (file != null) detail(one, file) { doomed = it } else folder(one) { doomed = it }
                }
            }
        }
    }
    doomed?.let { f ->
        AlertDialog({ doomed = null }, title = { Text(if (f.folder) "Ordner löschen?" else "Datei löschen?") }, text = { Text("„${f.name}“ wird von der SD-Karte der Uhr gelöscht. Das lässt sich nicht rückgängig machen.") },
            confirmButton = { TextButton({ doomed = null; p.act?.delete(f) }) { Text("Löschen", color = MaterialTheme.colorScheme.error) } },
            dismissButton = { TextButton({ doomed = null }) { Text("Behalten") } })
    }
}
private fun androidx.compose.foundation.lazy.LazyListScope.folder(p: FilesPage, delete: (WatchFile) -> Unit) {
    val s = p.state
    if (s.files == null) {
        item {
            if (s.error == null) LinearProgressIndicator(Modifier.fillMaxWidth())
            else Column(verticalArrangement = Arrangement.spacedBy(12.dp)) { Small(s.error, MaterialTheme.colorScheme.error); Second("Nochmal versuchen") { p.act?.reload() } }
        }
        return
    }
    if (s.files.isEmpty()) item {
        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Small("Dieser Ordner ist leer.")
            if (s.folder != "/") Second("Ordner löschen") { delete(WatchFile(s.folder, true)) }
        }
    }
    items(s.files, { it.path }) { f ->
        Row(Modifier.animateItem(soft(), soft(), soft(QUICK)).fillMaxWidth().clip(RoundedCornerShape(12.dp)).clickable { p.act?.choose(f) }.heightIn(min = 64.dp).padding(vertical = 8.dp),
            Arrangement.spacedBy(16.dp), Alignment.CenterVertically) {
            Icon(painterResource(if (f.folder) R.drawable.ic_app_files else if (f.music) R.drawable.ic_app_music else if (f.picture) R.drawable.ic_picture else R.drawable.ic_file),
                if (f.folder) "Ordner" else null, tint = if (f.folder) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant)
            Column(Modifier.weight(1f)) {
                Text(f.name, maxLines = 2, overflow = TextOverflow.Ellipsis)
                if (!f.folder) Small(listOfNotNull(WatchFile.size(f.size), f.day).joinToString(", "))
            }
        }
    }
    if (s.more) item { Small("In diesem Ordner liegen noch mehr Dateien. Gezeigt werden die ersten 1000.") }
    item { Box(Modifier.padding(top = 12.dp)) { Big("Datei vom Handy hierher laden", s.work == null, p.pick) } }
}
private fun androidx.compose.foundation.lazy.LazyListScope.detail(p: FilesPage, f: WatchFile, delete: (WatchFile) -> Unit) {
    val free = p.state.work == null
    item {
        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Small(listOfNotNull(WatchFile.size(f.size), f.day).joinToString(", "))
            when (val look = p.state.look) {
                is WatchFiles.Look.Picture -> Image(remember(look) { look.bitmap.asImageBitmap() }, "Bild ${f.name}", Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)), contentScale = ContentScale.FillWidth)
                WatchFiles.Look.None -> Small("Diese Datei lässt sich hier nicht anzeigen. Teile sie mit einer App, die das kann.")
                is WatchFiles.Look.Text -> {}
                null -> if (!f.music) Big("Ansehen", free) { p.act?.show(f) }
            }
            if (f.music) Big("Am Handy abspielen", free) { p.act?.play(f) }
        }
    }
    // Stück für Stück, sonst stockt ein langer Text
    (p.state.look as? WatchFiles.Look.Text)?.let { look ->
        items(look.text.lines().chunked(20)) { part -> SelectionContainer { Text(part.joinToString("\n"), Modifier.fillMaxWidth(), style = MaterialTheme.typography.bodyMedium) } }
    }
    item {
        Column(Modifier.padding(top = 12.dp), Arrangement.spacedBy(12.dp)) {
            Second("Auf dem Handy speichern", free) { p.act?.save(f) }
            Second("Teilen", free) { p.act?.share(f) }
            TextButton({ delete(f) }, Modifier.fillMaxWidth().heightIn(min = 52.dp), free) { Text("Löschen", color = if (free) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.outline) }
            if (f.size > 1_000_000) Small("Über Bluetooth dauert das ein paar Minuten. Was geladen ist, bleibt eine Weile auf dem Handy.")
        }
    }
}
