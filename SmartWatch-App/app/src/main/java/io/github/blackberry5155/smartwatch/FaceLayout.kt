package io.github.blackberry5155.smartwatch

/**
 * Ein Zifferblatt aus einzelnen Elementen. Text, Buchstaben und Masse wie in face.cpp der Firmware:
 * "Name|Art,x,y,Grösse,Farbe;..." mit der Mitte in Pixeln (410 x 502).
 */
data class FaceLayout(val name: String, val items: List<Item>) {
    /** [color]: RRGGBB oder t, h, r für die eingestellte Farbe von Text, Zeigern und Ringen. */
    data class Item(val kind: Char, val x: Int, val y: Int, val size: Int, val color: String) {
        fun rgb(look: Look) = when (color) { "t" -> look.text; "h" -> look.hands; "r" -> look.rings; else -> color.toIntOrNull(16) ?: 0xFFFFFF }
        /** Verschoben, aber immer mit der Mitte auf dem Display. */
        fun at(x: Int, y: Int) = copy(x = x.coerceIn(0, Pictures.WIDTH), y = y.coerceIn(0, Pictures.HEIGHT))
    }
    fun text() = name + "|" + items.joinToString(";") { "${it.kind},${it.x},${it.y},${it.size},${it.color}" }

    companion object {
        /** Reihenfolge wie im Editor; liefert auch den Startplatz: x, y, Grösse, Farbe. */
        val KINDS = linkedMapOf(
            'T' to "Uhrzeit", 'H' to "Zeiger", 'D' to "Datum", 'P' to "Schritte", 'B' to "Akku", 'M' to "Nachrichten", 'W' to "Wetter", 'E' to "Termin", 'A' to "Wecker",
            'I' to "Striche", 'R' to "Schrittring", 'C' to "Akkuring", 'U' to "Stunden", 'V' to "Minuten", 'S' to "Sekunden"
        )
        private val COLOR = Regex("[0-9A-Fa-f]{6}|[thr]")
        const val MAX_ITEMS = 20
        const val MAX_NAME = 20

        fun parse(line: String): FaceLayout? {
            val bar = line.indexOf('|')
            if (bar < 0) return null
            val items = line.substring(bar + 1).split(';').mapNotNull { one ->
                val p = one.split(',')
                if (p.size != 5 || p[0].length != 1 || p[0][0] !in KINDS || !COLOR.matches(p[4])) return@mapNotNull null
                val x = p[1].toIntOrNull(); val y = p[2].toIntOrNull(); val size = p[3].toIntOrNull()
                if (x == null || y == null || size == null || x !in 0..Pictures.WIDTH || y !in 0..Pictures.HEIGHT || size !in 1..3) null
                else Item(p[0][0], x, y, size, p[4])
            }.take(MAX_ITEMS)
            return if (items.isEmpty()) null else FaceLayout(name(line.take(bar)), items)
        }
        fun name(text: String) = Protocol.watchName(text.replace('|', ' ')).replace(Regex(" +"), " ").take(MAX_NAME).trim().ifEmpty { "Eigenes" }
        /** Füllen das ganze Zifferblatt: Zeiger, Striche, Ring und Zahlenkreis. */
        const val ROUND = "HIRC"
        /** Neues Element auf der freien Höhe, die seinem üblichen Platz am nächsten ist. */
        fun fresh(kind: Char, others: List<Item>): Item {
            val one = fresh(kind)
            if (kind in ROUND) return one
            fun free(y: Int) = others.none { it.kind !in ROUND && kotlin.math.abs(it.y - y) < 45 }
            return one.at(one.x, (60..440 step 10).sortedBy { kotlin.math.abs(it - one.y) }.firstOrNull(::free) ?: one.y)
        }
        /** Ein neues Element an einem Platz, an dem es meistens passt. */
        fun fresh(kind: Char) = when (kind) {
            'T' -> Item(kind, 205, 150, 3, "h"); 'H' -> Item(kind, 205, 251, 3, "h"); 'I' -> Item(kind, 205, 251, 3, "F0F0F0")
            'R' -> Item(kind, 205, 251, 3, "r"); 'C' -> Item(kind, 205, 251, 1, "r"); 'U' -> Item(kind, 205, 130, 3, "h"); 'V' -> Item(kind, 205, 245, 3, "FFFFFF")
            'D' -> Item(kind, 205, 330, 2, "t"); 'W' -> Item(kind, 205, 440, 1, "t")
            else -> Item(kind, 205, 380, 2, "t")
        }

        val BUILT_IN = listOf(
            "Termine|T,205,120,3,h;D,205,205,2,t;E,205,275,2,FFFFFF;A,205,325,2,t;W,205,378,1,t;B,150,430,2,t;M,260,430,2,t",
            "Groß|U,205,130,3,h;V,205,245,3,FFFFFF;D,205,345,3,t;A,205,405,1,t;B,205,440,1,t",
            "Klassisch|R,205,251,3,r;I,205,251,3,F0F0F0;E,205,176,1,t;D,205,326,2,t;A,205,362,1,t;H,205,251,3,h"
        ).map { parse(it)!! }
        val START = parse("Mein Zifferblatt|T,205,170,3,h;D,205,265,2,t;P,205,330,2,t;B,205,385,2,t")!!
    }
}
