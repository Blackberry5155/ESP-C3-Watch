package io.github.blackberry5155.smartwatch

import android.content.Context
import android.content.SharedPreferences
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

/** Nachrichten von der Uhr. Was gerade nicht geht, weil das Handy gesperrt ist, wartet hier. */
class Outbox(
    private val context: Context, private val settings: SharedPreferences, private val messages: Messages, private val contacts: Contacts,
    private val tell: (String) -> Boolean
) {
    enum class Status { WAITING, SENDING, SENT, FAILED }
    data class Item(
        val id: Long, val app: ChatApp, val name: String, val text: String, val at: Long, val status: Status = Status.WAITING,
        val note: String = "", val reported: Boolean = true
    )

    val items = MutableStateFlow(load())
    private var running: Job? = null

    fun add(id: Long, app: String, name: String, text: String) {
        if (items.value.any { it.id == id }) return
        val item = Item(id, ChatApp.entries.first { it.key == app }, name, text, System.currentTimeMillis())
        // Alte Einträge verschwinden, wartende nie
        items.value = (listOf(item) + items.value).let { all -> all.filterIndexed { i, it -> i < 20 || it.status == Status.WAITING } }
        save()
        kick()
    }
    fun remove(id: Long) {
        val item = items.value.firstOrNull { it.id == id } ?: return
        if (item.status == Status.SENDING) return
        if (item.status == Status.WAITING) change(id, Status.FAILED, "gelöscht")
        items.value = items.value.filter { it.id != id }
        save()
    }

    /** Verschickt alles, was jetzt geht. Wird auch beim Entsperren aufgerufen. */
    fun kick() {
        if (running?.isActive == true) return
        running = Hub.scope.launch {
            while (true) {
                val old = System.currentTimeMillis() - 12 * 3600_000L
                items.value.filter { it.status == Status.WAITING && it.at < old }.forEach { change(it.id, Status.FAILED, "nicht gesendet: 12 Stunden gesperrt") }
                val unlocked = !Phone.locked(context)
                val item = items.value.lastOrNull { it.status == Status.WAITING && (unlocked || it.note.isEmpty()) } ?: break
                process(item, unlocked)
            }
        }
    }
    private suspend fun process(item: Item, unlocked: Boolean) {
        if (messages.reply(item.app, item.name, item.text)) return change(item.id, Status.SENT, "gesendet")
        val contact = contacts.find(item.app, item.name)
        val control = ScreenControl.current
        when {
            contact == null -> change(item.id, Status.FAILED, "nicht gesendet: Antworten geht erst nach einer neuen Nachricht")
            control == null -> change(item.id, Status.FAILED, "nicht gesendet: Bedienungshilfe in der Handy-App einschalten")
            !unlocked -> change(item.id, Status.WAITING, "wartet: Handy entsperren")
            else -> {
                change(item.id, Status.SENDING, "wird gesendet...", quiet = true)
                val problem = runCatching { control.sendMessage(contact, item.text) }
                    .getOrElse { Log.add("Senden: ${it.javaClass.simpleName}"); "Fehler am Handy" }
                when (problem) {
                    null -> change(item.id, Status.SENT, "gesendet")
                    ScreenControl.LOCKED -> change(item.id, Status.WAITING, "wartet: Handy entsperren")
                    else -> change(item.id, Status.FAILED, "nicht gesendet: $problem")
                }
            }
        }
    }

    private fun line(i: Item) = Protocol.line("sent", "id" to i.id, "msg" to i.note)
    private fun change(id: Long, status: Status, note: String, quiet: Boolean = false) {
        items.value = items.value.map {
            if (it.id != id) it else it.copy(status = status, note = note).let { n -> n.copy(reported = quiet || tell(line(n))) }
        }
        save()
    }
    /** Nach dem Verbinden: was sich inzwischen geändert hat. */
    fun report() {
        items.value = items.value.map { if (it.reported) it else it.copy(reported = tell(line(it))) }
        save()
    }

    private fun save() = settings.edit().putString("outbox", JSONArray(items.value.map {
        JSONObject().put("id", it.id).put("app", it.app.key).put("name", it.name).put("text", it.text).put("at", it.at)
            .put("status", it.status.name).put("note", it.note).put("reported", it.reported)
    }).toString()).apply()
    private fun load(): List<Item> = runCatching {
        val a = JSONArray(settings.getString("outbox", "[]"))
        List(a.length()) { i ->
            val j = a.getJSONObject(i)
            val item = Item(j.getLong("id"), ChatApp.entries.first { it.key == j.getString("app") }, j.getString("name"), j.getString("text"), j.getLong("at"),
                Status.valueOf(j.getString("status")), j.getString("note"), j.getBoolean("reported"))
            // Mitten im Senden beendet: lieber nachfragen als doppelt schicken
            if (item.status == Status.SENDING) item.copy(status = Status.FAILED, note = "unklar, ob gesendet: bitte am Handy nachsehen", reported = false) else item
        }
    }.getOrDefault(emptyList())
}
