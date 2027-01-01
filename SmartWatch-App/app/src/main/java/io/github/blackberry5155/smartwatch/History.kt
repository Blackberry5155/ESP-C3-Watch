package io.github.blackberry5155.smartwatch

import java.io.File
import java.time.LocalDate
import java.time.YearMonth
import java.time.format.DateTimeFormatter
import java.time.temporal.TemporalAdjusters

/** Ein Messpunkt: [minute] seit 1970, [percent] 0 bis 100. */
data class Charge(val minute: Long, val percent: Int, val charging: Boolean)
/** So lange hält der Akku von 80 auf 20 %. Ist [measured] falsch, wurde nur der Teil [from] bis [to] gemessen und hochgerechnet. */
data class Endurance(val hours: Double, val measured: Boolean, val from: Int, val to: Int, val minute: Long)

/** Akkuverlauf der Uhr. Die Uhr sammelt auch im Schlaf und schickt ihn nach dem Verbinden. */
class BatteryLog(private val file: File) {
    @Volatile var all: List<Charge> = runCatching { parse(file.readText()) }.getOrDefault(emptyList()); private set

    /** Nimmt neue Punkte auf und liefert die letzte Minute, die jetzt sicher gespeichert ist, oder null. */
    fun add(text: String): Long? {
        val new = parse(text)
        if (new.isEmpty()) return null
        keep((all + new).associateBy { it.minute }.values.sortedBy { it.minute })
        return new.maxOf { it.minute }
    }
    fun replace(text: String) = keep(parse(text))
    fun text() = all.joinToString(",") { "${it.minute}:${it.percent}:${if (it.charging) 1 else 0}" }
    private fun keep(list: List<Charge>) {
        val newest = list.lastOrNull()?.minute ?: 0
        val kept = list.filter { it.minute > newest - DAYS * 1440 }
        val old = all
        all = kept
        val temp = File(file.path + ".neu")
        try {
            temp.writeText(text())
            if (!temp.renameTo(file)) throw Problem("Der Akkuverlauf liess sich nicht speichern.")
        } catch (e: Exception) { all = old; throw e }
    }

    companion object {
        const val DAYS = 60L
        private const val SOON = 24L * 60 * 366                       // eine falsch gestellte Uhr soll den Verlauf nicht löschen
        fun parse(text: String): List<Charge> = text.split(',').mapNotNull { one ->
            val p = one.trim().split(':').mapNotNull(String::toLongOrNull)
            if (p.size == 3 && p[0] in 28_000_000..System.currentTimeMillis() / 60_000 + SOON && p[1] in 0..100) Charge(p[0], p[1].toInt(), p[2] != 0L) else null
        }

        /** Die Zeiten zwischen dem Laden. Steigt der Stand, wurde geladen, während die Uhr aus war. Die letzte ist leer, solange die Uhr lädt. */
        private fun runs(all: List<Charge>): List<List<Charge>> {
            val runs = mutableListOf(mutableListOf<Charge>())
            for (c in all) {
                if (runs.last().lastOrNull()?.let { c.charging || it.percent < c.percent - 2 } == true) runs += mutableListOf<Charge>()
                if (!c.charging) runs.last() += c
            }
            return runs
        }
        private const val HIGH = 80
        private const val LOW = 20
        private const val ASLEEP = 3 * 60L                            // Minuten ohne Messung: Tiefschlaf oder aus, das zählt nicht

        /** Die letzte abgeschlossene Zeit zwischen dem Laden; gibt es noch keine brauchbare, die laufende. null: zu wenig gemessen. */
        fun endurance(all: List<Charge>): Endurance? {
            val runs = runs(all)
            val found = runs.mapIndexedNotNull { i, run ->
                val part = run.dropWhile { it.percent > HIGH }
                val low = maxOf(part.minOfOrNull { it.percent } ?: return@mapIndexedNotNull null, LOW)
                val until = part.take(part.indexOfFirst { it.percent <= low } + 1)
                val steps = until.zipWithNext().filter { (a, b) -> b.minute - a.minute <= ASLEEP }
                val used = steps.sumOf { (a, b) -> a.percent - b.percent }
                val minutes = steps.sumOf { (a, b) -> b.minute - a.minute }
                if (used < 10 || minutes < 30) return@mapIndexedNotNull null
                val measured = used >= HIGH - LOW - 5
                Triple(Endurance(minutes / 60.0 / used * (HIGH - LOW), measured, until.first().percent, until.last().percent, until.last().minute), used, measured || i < runs.lastIndex)
            }
            return (found.lastOrNull { (_, used, done) -> done && used >= 30 } ?: found.lastOrNull())?.first
        }

        /** Seit dem letzten Laden: verbrauchte Prozent pro Stunde. null: zu wenig gemessen. */
        fun drain(all: List<Charge>): Double? {
            val part = runs(all).last()
            if (part.size < 2) return null
            val hours = (part.last().minute - part.first().minute) / 60.0
            val used = part.first().percent - part.last().percent
            return if (hours >= 3 && used >= 3) used / hours else null
        }
        /** "4 Std." oder "2 Tage 5 Std." */
        fun duration(hours: Double): String {
            val h = Math.round(hours).toInt()
            if (h < 1) return "weniger als 1 Std."
            if (h < 48) return "$h Std."
            return "${h / 24} Tage" + if (h % 24 > 0) " ${h % 24} Std." else ""
        }
    }
}

/** Ein Balken der Schritte. [count] null: noch nicht gemessen oder in der Zukunft. */
data class StepDay(val date: LocalDate, val count: Int?)
object StepHistory {
    private val KEY = DateTimeFormatter.BASIC_ISO_DATE
    const val KEEP = 800
    fun key(date: LocalDate): String = date.format(KEY)
    /** "JJJJMMTT:Schritte,..." von der Uhr. */
    fun parse(text: String): Map<String, Int> = text.split(',').mapNotNull { one ->
        val day = one.substringBefore(':'); val count = one.substringAfter(':', "").toIntOrNull()
        if (count != null && count in 0..200_000 && valid(day)) day to count else null
    }.toMap()
    fun valid(day: String) = day.length == 8 && runCatching { LocalDate.parse(day, KEY) }.isSuccess
    fun merge(old: Map<String, Int>, new: Map<String, Int>): Map<String, Int> =
        (old.keys + new.keys).sorted().takeLast(KEEP).associateWith { maxOf(old[it] ?: 0, new[it] ?: 0) }

    /** Die Woche ab Montag oder der Monat, [back] Schritte vor heute. */
    fun span(all: Map<String, Int>, month: Boolean, back: Int, today: LocalDate): List<StepDay> {
        val first = if (month) YearMonth.from(today).minusMonths(back.toLong()).atDay(1) else today.with(TemporalAdjusters.previousOrSame(java.time.DayOfWeek.MONDAY)).minusWeeks(back.toLong())
        val days = if (month) first.lengthOfMonth() else 7
        return (0L until days).map { first.plusDays(it) }.map { StepDay(it, if (it > today) null else all[key(it)]) }
    }
    fun oldest(all: Map<String, Int>): LocalDate? = all.keys.filter(::valid).minOrNull()?.let { LocalDate.parse(it, KEY) }
}
