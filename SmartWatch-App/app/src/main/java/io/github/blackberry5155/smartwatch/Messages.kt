package io.github.blackberry5155.smartwatch

import android.app.Notification
import android.app.PendingIntent
import android.app.RemoteInput
import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.graphics.Bitmap
import android.graphics.drawable.Icon
import android.net.Uri
import android.os.Bundle
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import androidx.core.graphics.drawable.toBitmap

/** Mitteilungen des Handys: was auf die Uhr kommt, und Antworten darauf. */
class Messages(private val context: Context, private val settings: SharedPreferences, private val photos: Photos, private val send: (String) -> Unit) {
    class ReplyWay(val intent: PendingIntent, val inputs: Array<RemoteInput>)
    data class Line(val time: Long, val sender: String?, val text: String, val photo: Uri? = null)      // sender null: selbst geschrieben

    private val keys = HashMap<Long, String>()                 // Nummer auf der Uhr -> Mitteilung
    private val shown = HashMap<String, Long>()                // neueste gesendete Nachricht je Mitteilung
    private val content = HashMap<String, String>()
    private val waysById = HashMap<Long, ReplyWay>()
    private val waysByChat = HashMap<Pair<ChatApp, String>, ReplyWay>()
    private class Waiting(val id: Long, val chat: Boolean, val line: String)
    private val waiting = ArrayList<Waiting>()                 // solange die Uhr nicht verbunden ist
    private val places = object : LinkedHashMap<Long, Long>() {      // gesendete Nachricht -> Zeile auf der Uhr, in der sie steht
        override fun removeEldestEntry(eldest: Map.Entry<Long, Long>) = size > 200
    }
    // Was beim Start der App schon da war, kommt nicht noch einmal. Bleibt bis zum nächsten Start gleich.
    private val old = settings.getLong("seen", System.currentTimeMillis())
    private var maps: String? = null
    var navigation: String? = null; private set

    fun enabled(pkg: String) = settings.getBoolean("app:$pkg", true)
    fun enable(pkg: String, on: Boolean) = settings.edit().putBoolean("app:$pkg", on).apply()
    val knownApps: Set<String> get() = settings.getStringSet("apps", emptySet())!!

    fun posted(sbn: StatusBarNotification, rank: NotificationListenerService.Ranking?) {
        val n = sbn.notification
        val pkg = sbn.packageName
        if (pkg == context.packageName || n.flags and Notification.FLAG_GROUP_SUMMARY != 0) return
        if (pkg == MAPS && (n.category == Notification.CATEGORY_NAVIGATION || sbn.isOngoing)) {
            if (!enabled(pkg)) return
            val line = runCatching { Navigation.line(context, n) }.getOrNull() ?: return
            maps = sbn.key
            if (line != navigation) { navigation = line; if (Hub.normal) send(line) }
            return
        }
        val app = ChatApp.entries.firstOrNull { it.packageName == pkg }
        val calling = n.category == Notification.CATEGORY_CALL && n.fullScreenIntent != null
        if (sbn.isOngoing && !calling || n.category in SILENT) return
        if (calling && pkg in DIALERS) return                  // normale Anrufe meldet Calls

        if (pkg !in knownApps) settings.edit().putStringSet("apps", knownApps + pkg).apply()
        val id = number(sbn.key)
        val title = text(n, Notification.EXTRA_CONVERSATION_TITLE).ifEmpty { text(n, Notification.EXTRA_TITLE) }.let(::chatName)
        val way = n.actions?.firstOrNull { a -> a.remoteInputs?.any { it.allowFreeFormInput } == true }?.let { ReplyWay(it.actionIntent, it.remoteInputs) }
        if (way != null) {
            waysById[id] = way
            if (app != null && title.isNotEmpty()) waysByChat[app to title] = way
        }
        keys[id] = sbn.key
        if (!enabled(pkg)) return
        if (rank != null) {
            if (rank.importance < android.app.NotificationManager.IMPORTANCE_DEFAULT) return        // lautlos gestellt
            if (!rank.matchesInterruptionFilter() && settings.getBoolean("dnd", true)) return
        }

        val lines = if (calling) null else conversation(n)
        val body: String
        val at: Long                              // Nummer der Zeile auf der Uhr
        var time = sbn.postTime
        if (lines != null) {
            val before = shown[sbn.key] ?: old
            val fresh = lines.filter { it.sender != null && it.time > before }
            lines.maxOfOrNull { it.time }?.let { shown[sbn.key] = maxOf(before, it) }
            at = fresh.lastOrNull()?.let { number("${sbn.key}/${it.time}") } ?: 0
            fresh.takeLast(5).forEach { places[number("${sbn.key}/${it.time}")] = at }
            offer(id, sbn.key, lines)
            if (fresh.isEmpty()) return
            time = fresh.last().time
            val group = n.extras.getBoolean(Notification.EXTRA_IS_GROUP_CONVERSATION)
            body = fresh.takeLast(5).joinToString("\n") { if (group && !it.sender.isNullOrEmpty()) "${it.sender}: ${it.text}" else it.text }
        } else {
            body = text(n, Notification.EXTRA_BIG_TEXT).ifEmpty { text(n, Notification.EXTRA_TEXT) }
            if (title.isEmpty() && body.isEmpty()) return
            if (sbn.postTime <= old && sbn.key !in content) return
            if (content.put(sbn.key, title + "\n" + body) == title + "\n" + body) return
            at = number("${sbn.key}/${sbn.postTime}")
            if (!calling && (n.extras.containsKey(Notification.EXTRA_PICTURE) || n.extras.containsKey(Notification.EXTRA_PICTURE_ICON))) photos.offer(at, { picture(n) }) { pass(id, true, photoLine(id, at, at)) }
        }
        settings.edit().putLong("seen", maxOf(settings.getLong("seen", 0), sbn.postTime)).apply()
        val line = Protocol.line("notify", "id" to id, "src" to if (calling) "Anruf" else label(pkg), "title" to Protocol.fit(title, 300),
            "body" to Protocol.fit(body, 3000), "reply" to (way != null), "at" to at, "when" to time / 1000)
        pass(id, lines != null, line)
    }

    /** An die Uhr oder aufheben, bis sie da ist: von einem Chat die letzten Nachrichten, sonst nur den neusten Stand. */
    private fun pass(id: Long, chat: Boolean, line: String) {
        if (Hub.ble.ready) return send(line)
        if (!chat) waiting.removeAll { it.id == id }
        waiting += Waiting(id, chat, line)
        if (waiting.count { it.id == id } > 6) waiting.removeAt(waiting.indexOfFirst { it.id == id })
        if (waiting.size > 40) waiting.removeAt(0)         // im Tiefschlaf kommt über Nacht einiges zusammen
    }
    private fun photoLine(id: Long, at: Long, photo: Long) = Protocol.line("photo", "id" to id, "at" to at, "p" to photo)
    /** Fotos zu Nachrichten, die schon auf der Uhr stehen. Signal liefert sie oft erst nach, wenn sie geladen sind. */
    private fun offer(id: Long, key: String, lines: List<Line>) = lines.forEach { l ->
        val photo = number("$key/${l.time}")
        val at = places[photo]
        if (l.photo != null && l.sender != null && at != null) photos.offer(photo, { photos.open(l.photo) }) { pass(id, true, photoLine(id, at, photo)) }
    }
    @Suppress("DEPRECATION")
    private fun picture(n: Notification): Bitmap? = n.extras.getParcelable(Notification.EXTRA_PICTURE)
        ?: n.extras.getParcelable<Icon>(Notification.EXTRA_PICTURE_ICON)?.loadDrawable(context)?.toBitmap()

    fun removed(sbn: StatusBarNotification) {
        if (sbn.key == maps) {
            maps = null
            navigation = null
            send(Protocol.line("nav", "instr" to "", "distance" to "", "eta" to "", "action" to "", "icon" to ""))
            return
        }
        val id = number(sbn.key)
        waiting.removeAll { it.id == id }
        content.remove(sbn.key)
        if (keys.remove(id) != null) send(Protocol.line("notify-", "id" to id))
        // waysByChat bleibt: Antworten geht meist auch noch, wenn die Mitteilung schon weg ist
    }

    fun flush() { waiting.forEach { send(it.line) }; waiting.clear() }

    fun dismiss(id: Long) { keys[id]?.let { NotificationWatcher.current?.cancelNotification(it) } }

    fun reply(id: Long, text: String) { if (!use(waysById[id], text)) Hub.toast("Antwort nicht möglich") }
    /** false: für diesen Chat gibt es keine Mitteilung zum Antworten. */
    fun reply(app: ChatApp, chat: String, text: String): Boolean {
        val way = waysByChat[app to chat] ?: return false
        if (use(way, text)) return true
        waysByChat.remove(app to chat)
        return false
    }
    private fun use(way: ReplyWay?, text: String): Boolean {
        if (way == null) return false
        val intent = Intent()
        val results = Bundle()
        way.inputs.filter { it.allowFreeFormInput }.forEach { results.putCharSequence(it.resultKey, text) }
        RemoteInput.addResultsToIntent(way.inputs, intent, results)
        return runCatching { way.intent.send(context, 0, intent) }.onFailure { Log.add("Antwort: ${it.javaClass.simpleName}") }.isSuccess
    }

    fun label(pkg: String): String = ChatApp.entries.firstOrNull { it.packageName == pkg }?.title ?: runCatching {
        context.packageManager.run { getApplicationLabel(getApplicationInfo(pkg, 0)) }
    }.getOrNull()?.let(Protocol::watchName)?.ifEmpty { null } ?: pkg.substringAfterLast('.')

    companion object {
        const val MAPS = "com.google.android.apps.maps"
        private val DIALERS = setOf("com.google.android.dialer", "com.android.dialer", "com.android.server.telecom", "com.samsung.android.incallui")
        private val SILENT = setOf(Notification.CATEGORY_TRANSPORT, Notification.CATEGORY_SERVICE, Notification.CATEGORY_PROGRESS)
        private fun text(n: Notification, key: String) = Protocol.watchText(n.extras.getCharSequence(key))

        /** Nummer für die Uhr: gleich bei jeder Aktualisierung derselben Mitteilung. */
        fun number(key: String): Long = (key.hashCode().toLong() and 0x7fffffff).coerceAtLeast(1)

        /** „Familie (3 Nachrichten)“ -> „Familie“ */
        fun chatName(title: String) = Protocol.watchName(title).replace(Regex(" \\(\\d+ [^)]*\\)$"), "")

        fun conversation(n: Notification): List<Line>? {
            @Suppress("DEPRECATION")
            val raw = n.extras.getParcelableArray(Notification.EXTRA_MESSAGES) ?: return null
            return Notification.MessagingStyle.Message.getMessagesFromBundleArray(raw).map {
                val photo = it.dataUri?.takeIf { _ -> it.dataMimeType?.startsWith("image/") == true }
                val text = Protocol.watchText(it.text).ifEmpty { if (photo != null) "Foto" else "(Emoji, Bild oder Sprachnachricht)" }
                Line(it.timestamp, it.senderPerson?.let { p -> Protocol.watchName(p.name) }, text, photo)
            }
        }
    }
}

class NotificationWatcher : NotificationListenerService() {
    override fun onListenerConnected() {
        Log.add("Mitteilungen: Zugriff ok")
        current = this
        runCatching { activeNotifications.sortedBy { it.postTime }.forEach { Hub.messages.posted(it, rank(it, currentRanking)) } }
        Hub.music.start()
    }
    private fun rank(sbn: StatusBarNotification, map: RankingMap) = Ranking().takeIf { map.getRanking(sbn.key, it) }
    override fun onListenerDisconnected() { current = null }
    override fun onNotificationPosted(sbn: StatusBarNotification, ranking: RankingMap) {
        runCatching { Hub.messages.posted(sbn, rank(sbn, ranking)) }.onFailure { Log.add("Mitteilung: ${it.javaClass.simpleName}") }
    }
    override fun onNotificationRemoved(sbn: StatusBarNotification) = Hub.messages.removed(sbn)

    companion object { var current: NotificationWatcher? = null; private set }
}
