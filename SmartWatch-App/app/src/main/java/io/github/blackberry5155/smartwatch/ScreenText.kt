package io.github.blackberry5155.smartwatch

/** Ein Element auf dem Bildschirm, so weit es fürs Lesen und Tippen gebraucht wird. */
data class Item(
    val text: String, val description: String, val id: String, val button: Boolean, val editable: Boolean, val top: Int = 0
)

/** Reine Textregeln, damit sie sich ohne Handy prüfen lassen. */
object ScreenText {
    fun same(a: String, b: String) = squash(a) == squash(b)
    fun squash(s: String) = s.replace(Regex("\\s+"), " ").trim()

    private val SEND = Regex("^(nachricht |prompt |message |anfrage )?(senden|absenden|send|submit)( message| prompt)?$", RegexOption.IGNORE_CASE)
    fun isSend(i: Item) = !i.editable && (SEND.matches(i.description.trim()) || i.id.endsWith(":id/send") || i.id.endsWith(":id/send_button"))

    private val SHUTTER = Regex("(foto|bild) (aufnehmen|machen)|auslöser|aufnahme|take (a )?(photo|picture)|shutter|(video)?aufnahme starten|start (video|recording)", RegexOption.IGNORE_CASE)
    /** Der Auslöser einer Kamera-App; je nach Hersteller verrät ihn der Name oder die Beschreibung. */
    fun shutter(items: List<Item>): Item? = items.firstOrNull { it.id.substringAfterLast('/').lowercase() in setOf("shutter_button", "shutter") }
        ?: items.firstOrNull { SHUTTER.matches(it.description.trim()) }

    private val STOP = Regex("(antwort|generierung).*(stopp|anhalten|beenden)|^stopp?( response| generating)?$|^stop\\b", RegexOption.IGNORE_CASE)
    fun isBusy(items: List<Item>) = items.any { !it.editable && STOP.containsMatchIn(it.description.trim()) }

    // Beschriftungen der Gemini-App, die nicht zur Antwort gehören
    private val LABEL = Regex(
        "^(gemini|kopieren|copy|teilen|share|mehr|more|quellen|sources|gute antwort|schlechte antwort|good response|bad response|" +
            "vorlesen|listen|noch einmal.*|redo|denkprozess.*|show thinking.*|gedankengang.*|frag gemini.*|gemini fragen.*|ask gemini.*|du|you|" +
            "(\\d\\.\\d )?(flash|pro|schnell|fast|thinking).{0,20}|gemini (ist eine ki|kann fehler|can make|is ai).*|.*kann fehler machen.*)$",
        RegexOption.IGNORE_CASE
    )

    /**
     * Zeilen der Antwort: alles nach der Frage bis zum Eingabefeld. Steht die Frage nicht (mehr) auf dem Bildschirm,
     * zählt alles, was vor dem Absenden noch nicht da war.
     */
    fun answer(items: List<Item>, question: String, before: Set<String>): List<String> {
        val q = squash(question)
        val start = items.indexOfLast { !it.editable && squash(it.text.ifEmpty { it.description }).endsWith(q) }
        val lines = mutableListOf<String>()
        for ((i, item) in items.withIndex()) {
            if (i <= start) continue
            if (item.editable) { if (start >= 0 && lines.isNotEmpty()) break else continue }
            val text = item.text.trim()
            if (text.isEmpty() || item.button || LABEL.matches(squash(text))) continue
            if (start < 0 && (squash(text) in before || q.contains(squash(text)))) continue
            if (lines.isNotEmpty() && squash(lines.last()).contains(squash(text))) continue        // Teil des vorigen Elements
            lines += text
        }
        return lines
    }

    /** Hängt nach dem Weiterscrollen nur das an, was noch fehlt. */
    fun merge(have: List<String>, next: List<String>): List<String> {
        val seen = have.map(::squash).toMutableSet()
        return have + next.filter { seen.add(squash(it)) }
    }
}
