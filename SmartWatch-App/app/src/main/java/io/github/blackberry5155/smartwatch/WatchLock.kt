package io.github.blackberry5155.smartwatch

import android.content.SharedPreferences
import kotlinx.coroutines.flow.MutableStateFlow
import org.json.JSONObject
import java.security.MessageDigest
import java.security.SecureRandom

/**
 * PIN und Sperre der Uhr. Was man hier umstellt, wartet, bis die Uhr wach ist. Die PIN selbst speichert die App nie;
 * zur Uhr geht nur ein Prüfwert (wie in lock.cpp der Firmware).
 */
class WatchLock(private val store: SharedPreferences, private val send: (String) -> Boolean) {
    /** [pin]: Die Uhr hat eine PIN. [lost]: vom Handy aus gesperrt. */
    data class State(val pin: Boolean = false, val lost: Boolean = false, val waiting: Boolean = false)

    private var reported = State(store.getBoolean("lockPin", false), store.getBoolean("lockLost", false))
    private var pending = store.getString("lockPending", null)?.let { runCatching { JSONObject(it) }.getOrNull() } ?: JSONObject()
    private var sent = false
    val state = MutableStateFlow(now())

    private fun now(): State {
        val pin = if (pending.has("hash")) pending.getString("hash").isNotEmpty() else reported.pin
        return State(pin, pin && if (pending.has("lost")) pending.getBoolean("lost") else reported.lost, pending.length() > 0)
    }
    private fun save() {
        store.edit().putBoolean("lockPin", reported.pin).putBoolean("lockLost", reported.lost).putString("lockPending", if (pending.length() > 0) pending.toString() else null).apply()
        state.value = now()
    }
    fun setPin(pin: String) {
        if (!valid(pin)) return
        val salt = ByteArray(8).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) }
        pending.put("salt", salt).put("hash", hash(salt, pin))
        go()
    }
    fun removePin() { pending.put("salt", "").put("hash", ""); pending.remove("lost"); go() }
    fun setLost(on: Boolean) { if (now().pin) { pending.put("lost", on); go() } }

    private fun go() { sent = false; save(); flush() }
    private fun flush() {
        if (pending.length() == 0) return
        val fields = pending.keys().asSequence().map { it to pending.get(it) }.toList()
        sent = send(Protocol.line("lock", *fields.toTypedArray()))
    }
    /** Die Uhr meldet ihren Stand nach dem Verbinden und nach jeder Änderung. */
    fun report(j: JSONObject) {
        reported = State(j.optBoolean("pin"), j.optBoolean("lost"))
        val done = sent && (!pending.has("hash") || pending.getString("hash").isNotEmpty() == reported.pin) && (!pending.has("lost") || pending.getBoolean("lost") == reported.lost)
        if (done) pending = JSONObject()
        save()
        if (!sent) flush()
    }
    fun lostConnection() { sent = false }
    fun forget() { reported = State(); pending = JSONObject(); sent = false; save() }

    companion object {
        val LENGTH = 4..8
        fun valid(pin: String) = pin.length in LENGTH && pin.all { it in '0'..'9' }
        fun hash(salt: String, pin: String): String {
            val sha = MessageDigest.getInstance("SHA-256")
            var h = sha.digest((salt + pin).toByteArray())
            repeat(999) { h = sha.digest(h) }
            return h.joinToString("") { "%02x".format(it) }
        }
    }
}
