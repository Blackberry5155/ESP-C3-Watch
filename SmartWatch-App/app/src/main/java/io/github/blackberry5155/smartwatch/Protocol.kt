package io.github.blackberry5155.smartwatch

/** Zeilen zur Uhr: `GB({...})`, nur ASCII, alles andere als \uXXXX. Zeilen von der Uhr sind normales JSON. */
object Protocol {
    const val MAX_LINE = 5500                    // die Uhr nimmt höchstens 6000 Zeichen an

    private fun known(c: Char) = c == '\n' || c in ' '..'~' || c in '\u00a0'..'\u00ff' || c in '\u2013'..'\u2026' || c == '€'

    /** Nur Zeichen, die die Schrift der Uhr kennt. Namen werden auf beiden Seiten in dieser Form verglichen. */
    fun watchText(text: CharSequence?): String = (text ?: "").toString()
        .replace("\r", "").replace('\t', ' ').replace('\u202f', ' ').replace('\u2009', ' ').replace('\u00a0', ' ')
        .filter(::known).replace(Regex(" {2,}"), " ").trim()

    fun watchName(text: CharSequence?): String = watchText(text).replace('\n', ' ').trim()

    fun line(type: String, vararg fields: Pair<String, Any?>): String {
        val out = StringBuilder("GB({\"t\":").append(quote(type))
        for ((key, value) in fields) {
            if (value == null) continue
            out.append(',').append(quote(key)).append(':')
            if (value is CharSequence) out.append(quote(value.toString())) else out.append(value)
        }
        return out.append("})\n").toString()
    }

    /** Kürzt den Text so, dass er kodiert höchstens [max] Zeichen braucht. */
    fun fit(text: String, max: Int): String {
        var used = 0
        for ((i, c) in text.withIndex()) {
            used += quoteChar(c).length
            if (used > max) return text.take(i).trimEnd() + "..."
        }
        return text
    }

    private fun quoteChar(c: Char) = when {
        c == '"' || c == '\\' -> "\\$c"
        c == '\n' -> "\\n"
        c in ' '..'~' -> c.toString()
        c < ' ' -> ""
        else -> "\\u%04x".format(c.code)
    }

    fun quote(text: String): String = buildString { append('"'); text.forEach { append(quoteChar(it)) }; append('"') }

    /** 2.10.0 ist neuer als 2.9.1; ein „v“ davor stört nicht. */
    fun isNewer(candidate: String, current: String): Boolean {
        fun parts(v: String) = Regex("\\d+").findAll(v).mapNotNull { it.value.toIntOrNull() }.toList()
        val a = parts(candidate); val b = parts(current)
        for (i in 0 until maxOf(a.size, b.size)) {
            val d = a.getOrElse(i) { 0 } - b.getOrElse(i) { 0 }
            if (d != 0) return d > 0
        }
        return false
    }
}

/** Gegenstück zu adpcm.h in der Firmware. */
object Adpcm {
    private val STEPS = intArrayOf(
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
        157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
        1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
        12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
    )

    /** Liefert 16-Bit-Werte, niederwertiges Byte zuerst. */
    fun decode(data: ByteArray): ByteArray {
        val out = ByteArray(data.size * 4)
        var value = 0; var index = 0; var n = 0
        for (b in data) for (code in intArrayOf(b.toInt() and 15, b.toInt() shr 4 and 15)) {
            val step = STEPS[index]
            var change = step shr 3
            if (code and 4 != 0) change += step
            if (code and 2 != 0) change += step shr 1
            if (code and 1 != 0) change += step shr 2
            value = (if (code and 8 != 0) value - change else value + change).coerceIn(-32768, 32767)
            index = (index + if (code and 4 != 0) 2 * (code and 3) + 2 else -1).coerceIn(0, 88)
            out[n++] = value.toByte(); out[n++] = (value shr 8).toByte()
        }
        return out
    }
}

/** Setzt die Tonpakete zusammen. Pakete kommen der Reihe nach; nach einer Lücke schickt die Uhr ab der Bestätigung neu. */
class VoiceBuffer(val id: Long, val size: Int) {
    private val data = ByteArray(size)
    private var sinceAck = 0
    private var gapAt = -1
    var received = 0; private set
    val complete get() = received == size

    /** Liefert die Position, die jetzt bestätigt werden soll, oder null. */
    fun add(packet: ByteArray): Int? {
        if (packet.size < 5) return null
        val offset = (0..3).fold(0) { v, i -> v or (packet[i].toInt() and 255 shl 8 * i) }
        val n = packet.size - 4
        if (offset != received || offset + n > size) {
            if (offset <= received && offset + n <= received) return received      // schon da: Bestätigung ging verloren
            return if (gapAt == received) null else received.also { gapAt = received }
        }
        packet.copyInto(data, offset, 4)
        received += n
        if (++sinceAck < 4 && !complete) return null
        sinceAck = 0
        return received
    }

    fun pcm() = Adpcm.decode(data)
}
