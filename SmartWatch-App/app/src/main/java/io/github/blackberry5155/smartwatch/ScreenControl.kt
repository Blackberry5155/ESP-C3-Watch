package io.github.blackberry5155.smartwatch

import android.accessibilityservice.AccessibilityService
import android.app.Activity
import android.app.KeyguardManager
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.graphics.Rect
import android.net.Uri
import android.os.Bundle
import android.os.PowerManager
import android.os.SystemClock
import android.provider.ContactsContract
import android.provider.MediaStore
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

object Phone {
    fun locked(context: Context) = context.getSystemService(KeyguardManager::class.java).isKeyguardLocked
    fun screenOn(context: Context) = context.getSystemService(PowerManager::class.java).isInteractive
}

/** Schaltet kurz den Bildschirm ein. Von hier aus darf der Dienst auch Mikrofon und Standort benutzen. */
class WakeActivity : Activity() {
    override fun onResume() {
        super.onResume()
        WatchService.start(this)
        window.decorView.postDelayed({ finish() }, 300)
    }
}

/** Bedient WhatsApp, Signal, die Gemini-App und die Kamera, aber nur während eines Auftrags von der Uhr. */
class ScreenControl : AccessibilityService() {
    private val busy = Mutex()

    override fun onServiceConnected() {
        // Welche Kamera-App ein Handy hat, steht erst hier fest
        runCatching { serviceInfo = serviceInfo.apply { packageNames = (packageNames.orEmpty().toSet() + cameras()).toTypedArray() } }
        current = this
        Log.add("Bedienungshilfe: ein")
    }
    override fun onUnbind(intent: Intent?): Boolean { current = null; return super.onUnbind(intent) }
    override fun onAccessibilityEvent(event: AccessibilityEvent?) = Unit
    override fun onInterrupt() = Unit

    // ---------- Bildschirm lesen ----------
    private class Node(val info: AccessibilityNodeInfo, val item: Item)

    private fun nodes(packages: Set<String>): List<Node> {
        val root = rootInActiveWindow ?: return emptyList()
        if (root.packageName?.toString() !in packages) return emptyList()
        val out = mutableListOf<Node>()
        val area = Rect()
        fun walk(n: AccessibilityNodeInfo) {
            if (out.size > 3000) return
            n.getBoundsInScreen(area)
            out += Node(n, Item(n.text?.toString().orEmpty(), n.contentDescription?.toString().orEmpty(), n.viewIdResourceName.orEmpty(),
                n.className?.endsWith("Button") == true, n.isEditable, area.top))
            for (i in 0 until n.childCount) n.getChild(i)?.let(::walk)
        }
        walk(root)
        return out
    }
    /** Für die Fehlersuche: Aufbau des Bildschirms ohne Texte. */
    private fun describe(why: String, nodes: List<Node>) {
        Log.add("$why (${nodes.size} Elemente, Fenster ${rootInActiveWindow?.packageName})")
        for (n in nodes) {
            val i = n.item
            if (i.id.isEmpty() && !i.editable && !n.info.isClickable) continue
            Log.add("  ${n.info.className?.toString()?.substringAfterLast('.')} ${i.id.substringAfterLast('/')} " +
                "text=${i.text.length} beschr=${if (ScreenText.isSend(i)) i.description else i.description.length} ${if (i.editable) "Eingabe " else ""}${if (n.info.isEnabled) "" else "aus"}")
        }
    }
    private fun click(node: AccessibilityNodeInfo): Boolean {
        var n: AccessibilityNodeInfo? = node
        repeat(4) {
            if (n?.isClickable == true) return n!!.performAction(AccessibilityNodeInfo.ACTION_CLICK)
            n = n?.parent
        }
        return false
    }
    private fun type(node: AccessibilityNodeInfo, text: String): Boolean {
        node.performAction(AccessibilityNodeInfo.ACTION_FOCUS)
        return node.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT,
            Bundle().apply { putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, text) })
    }
    private suspend fun <T : Any> wait(ms: Long, step: Long = 200, find: () -> T?): T? {
        val end = SystemClock.elapsedRealtime() + ms
        while (true) {
            find()?.let { return it }
            if (SystemClock.elapsedRealtime() > end) return null
            delay(step)
        }
    }
    private suspend fun wakeUp(): Boolean {
        if (!Phone.screenOn(this)) {
            startActivity(Intent(this, WakeActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            wait(2000) { Phone.screenOn(this).takeIf { it } }
            delay(500)
        }
        return !Phone.locked(this)
    }
    private fun goBack(before: String?) {
        val intent = before?.takeIf { it != packageName }?.let { packageManager.getLaunchIntentForPackage(it) }
        if (intent == null) performGlobalAction(GLOBAL_ACTION_HOME) else runCatching { startActivity(intent) }
    }

    // ---------- Nachricht senden ----------
    /** Liefert null, wenn die Nachricht abgeschickt wurde, sonst den Grund. */
    suspend fun sendMessage(contact: Contacts.Entry, text: String): String? = busy.withLock {
        if (!wakeUp()) return LOCKED
        val app = setOf(contact.app.packageName)
        val before = rootInActiveWindow?.packageName?.toString()
        Hub.toast("Nachricht von der Uhr wird gesendet")
        val row = Intent(Intent.ACTION_VIEW).setDataAndType(ContentUris.withAppendedId(ContactsContract.Data.CONTENT_URI, contact.row), contact.app.mimeType)
        val link = Intent(Intent.ACTION_VIEW, Uri.parse("https://api.whatsapp.com/send?phone=${contact.phone}&text=${Uri.encode(text)}"))
        val byLink = contact.app == ChatApp.WHATSAPP && contact.phone.isNotEmpty()
        val intent = (if (byLink) link else row).setPackage(contact.app.packageName).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
        if (runCatching { startActivity(intent) }.isFailure) return "${contact.app.title} lässt sich nicht öffnen"
        try {
            // Der richtige Chat ist offen, wenn oben der Name steht oder der Link genau diesen Text eingesetzt hat
            val height = resources.displayMetrics.heightPixels
            fun rightChat(all: List<Node>, entry: Node) = byLink && ScreenText.same(entry.item.text, text) ||
                all.any { !it.item.editable && it.item.top < height / 6 && it.item.text.isNotEmpty() && Protocol.watchName(it.item.text) == contact.title }
            val entry = wait(12_000) {
                if (Phone.locked(this)) return@wait null
                val all = nodes(app)
                all.firstOrNull { it.item.editable && it.item.id.substringAfterLast('/') in ENTRY }?.takeIf { rightChat(all, it) }
            }
            if (Phone.locked(this)) return LOCKED
            if (entry == null) { describe("Senden: Chat nicht erkannt", nodes(app)); return "Chat nicht gefunden" }
            if (!ScreenText.same(entry.item.text, text)) type(entry.info, text)
            // Unmittelbar vor dem Absenden alles noch einmal prüfen
            val send = wait(4000) {
                val all = nodes(app)
                val field = all.firstOrNull { it.item.editable && it.item.id.substringAfterLast('/') in ENTRY }
                if (field == null || !ScreenText.same(field.item.text, text) || !rightChat(all, field)) null
                else all.firstOrNull { ScreenText.isSend(it.item) && it.info.isEnabled }
            }
            if (send == null) { describe("Senden: Knopf nicht gefunden", nodes(app)); return "Senden-Knopf nicht gefunden" }
            if (!click(send.info)) return "Senden-Knopf reagiert nicht"
            val gone = wait(4000) {
                val field = nodes(app).firstOrNull { it.item.editable && it.item.id.substringAfterLast('/') in ENTRY }
                (field != null && !ScreenText.same(field.item.text, text)).takeIf { it }
            }
            delay(400)
            return if (gone != null) null else "unklar, bitte am Handy nachsehen"
        } finally { goBack(before) }
    }

    // ---------- Kamera ----------
    private fun cameras() = packageManager.queryIntentActivities(Intent(MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA), 0).map { it.activityInfo.packageName }.toSet()

    /** Drückt den Auslöser der offenen Kamera. Geht auch auf dem Sperrbildschirm. Liefert den Text für die Uhr. */
    suspend fun shoot(): String {
        if (!busy.tryLock()) return BUSY
        try {
            val apps = cameras()
            if (!Phone.screenOn(this) || rootInActiveWindow?.packageName?.toString() !in apps) return "Öffne zuerst die Kamera."
            val button = wait(3000) { nodes(apps).let { all -> ScreenText.shutter(all.map(Node::item))?.let { s -> all.first { it.item === s } } } }
            if (button == null) { describe("Kamera: kein Auslöser", nodes(apps)); return "Auslöser nicht gefunden" }
            return if (click(button.info)) "Ausgelöst" else "Der Auslöser reagiert nicht."
        } finally { busy.unlock() }
    }
    suspend fun openCamera(): String {
        if (!busy.tryLock()) return BUSY
        try {
            val open = wakeUp()
            val action = if (open) MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA else MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA_SECURE
            if (runCatching { startActivity(Intent(action).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }.isFailure) return "Die Kamera lässt sich nicht öffnen."
            val apps = cameras()
            return if (wait(7000) { (rootInActiveWindow?.packageName?.toString() in apps).takeIf { it } } != null) "Kamera ist offen" else "Die Kamera ist nicht aufgegangen."
        } finally { busy.unlock() }
    }

    // ---------- Gemini ----------
    class Answer(val ok: Boolean, val text: String)

    suspend fun askGemini(question: String, fresh: Boolean): Answer = busy.withLock {
        if (!wakeUp()) return Answer(false, "Das Handy ist gesperrt.")
        val before = rootInActiveWindow?.packageName?.toString()
        val intent = packageManager.getLaunchIntentForPackage(GEMINI) ?: return Answer(false, "Die Gemini-App ist nicht installiert.")
        if (runCatching { startActivity(intent) }.isFailure) return Answer(false, "Die Gemini-App lässt sich nicht öffnen.")
        try {
            delay(700)
            if (fresh) wait(3000) { nodes(GEMINI_WINDOWS).firstOrNull { NEW_CHAT.matches(it.item.description.trim()) || NEW_CHAT.matches(it.item.text.trim()) } }
                ?.let { click(it.info); delay(800) }
            var opened = false
            val field = wait(10_000) {
                val all = nodes(GEMINI_WINDOWS)
                all.firstOrNull { it.item.editable } ?: run {
                    // Manchmal ist das Eingabefeld erst nach einem Tipp da
                    if (!opened) all.firstOrNull { PROMPT.containsMatchIn(it.item.text + it.item.description) }?.let { opened = click(it.info) }
                    null
                }
            }
            if (field == null) { describe("Gemini: kein Eingabefeld", nodes(GEMINI_WINDOWS)); return Answer(false, "In der Gemini-App fehlt das Eingabefeld.") }
            val old = nodes(GEMINI_WINDOWS).map { ScreenText.squash(it.item.text) }.filter { it.isNotEmpty() }.toSet()
            type(field.info, question)
            val send = wait(5000) {
                val all = nodes(GEMINI_WINDOWS)
                if (all.none { it.item.editable && ScreenText.same(it.item.text, question) }) null
                else all.firstOrNull { ScreenText.isSend(it.item) && it.info.isEnabled }
            }
            if (send == null || !click(send.info)) { describe("Gemini: kein Senden-Knopf", nodes(GEMINI_WINDOWS)); return Answer(false, "In der Gemini-App fehlt der Senden-Knopf.") }

            var text = emptyList<String>()
            var changed = SystemClock.elapsedRealtime()
            val end = changed + 90_000
            while (SystemClock.elapsedRealtime() < end) {
                delay(400)
                if (Phone.locked(this)) return Answer(false, "Das Handy wurde gesperrt.")
                val items = nodes(GEMINI_WINDOWS).map { it.item }
                val now = ScreenText.answer(items, question, old)
                if (now != text) { text = now; changed = SystemClock.elapsedRealtime() }
                val still = SystemClock.elapsedRealtime() - changed
                if (text.isNotEmpty() && still > if (ScreenText.isBusy(items)) 15_000 else 2500) break
            }
            if (text.isEmpty()) { describe("Gemini: keine Antwort", nodes(GEMINI_WINDOWS)); return Answer(false, "Gemini hat nicht geantwortet.") }
            for (i in 1..6) {                     // lange Antworten: weiter unten steht noch mehr
                if (text.sumOf { it.length } > 4000) break
                val list = nodes(GEMINI_WINDOWS).lastOrNull { it.info.isScrollable && it.info.actionList.contains(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD) } ?: break
                if (!list.info.performAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)) break
                delay(600)
                val more = ScreenText.merge(text, ScreenText.answer(nodes(GEMINI_WINDOWS).map { it.item }, question, old + text.map(ScreenText::squash)))
                if (more.size == text.size) break
                text = more
            }
            return Answer(true, text.joinToString("\n"))
        } finally { goBack(before) }
    }

    companion object {
        var current: ScreenControl? = null; private set
        const val LOCKED = "gesperrt"
        private const val BUSY = "Das Handy ist gerade beschäftigt."
        const val GEMINI = "com.google.android.apps.bard"
        // Je nach Version gehört das Fenster der Gemini-App oder der Google-App
        private val GEMINI_WINDOWS = setOf(GEMINI, "com.google.android.googlequicksearchbox")
        private val ENTRY = setOf("entry", "embedded_text_editor")
        private val NEW_CHAT = Regex("(neuer chat|new chat|neue unterhaltung)( starten)?", RegexOption.IGNORE_CASE)
        private val PROMPT = Regex("frag(e|en)? gemini|gemini fragen|ask gemini|prompt (hier )?eingeben|enter a prompt|tippen", RegexOption.IGNORE_CASE)
    }
}
