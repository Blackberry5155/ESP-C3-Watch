package io.github.blackberry5155.smartwatch

import org.json.JSONObject
import java.util.Locale
import kotlin.math.*

data class Place(val name: String, val detail: String, val lat: Double, val lon: Double) {
    fun json(): JSONObject = JSONObject().put("name", name).put("detail", detail).put("lat", lat).put("lon", lon)
    fun same(o: Place) = Geo.meters(lat, lon, o.lat, o.lon) < 15
    companion object { fun of(j: JSONObject) = Place(j.getString("name"), j.optString("detail"), j.getDouble("lat"), j.getDouble("lon")) }
}

/** [near] und [now]: So viele Meter vor dem Abbiegen wird angesagt. [arrive]: So nah gilt das Ziel als erreicht. */
enum class Travel(val key: String, val title: String, val near: Int, val now: Int, val arrive: Int) {
    CAR("car", "Auto", 400, 70, 40), BIKE("bike", "Fahrrad", 130, 35, 25), FOOT("foot", "Zu Fuss", 60, 18, 20);
    companion object { fun of(key: String?) = entries.find { it.key == key } ?: CAR }
}

/** [at]: Nummer des Punkts auf der Route. [action] wie in drawArrow() der Firmware. */
data class Turn(val at: Int, val action: String, val text: String)

class Route(val lat: DoubleArray, val lon: DoubleArray, val turns: List<Turn>, val seconds: Double) {
    /** Meter vom Start bis zu jedem Punkt. */
    val along: DoubleArray = DoubleArray(lat.size).also { for (i in 1 until it.size) it[i] = it[i - 1] + Geo.meters(lat[i - 1], lon[i - 1], lat[i], lon[i]) }
    val meters: Double get() = along.last()
}

object Geo {
    const val DEGREE = 111_195.0                   // Meter je Breitengrad
    fun meters(a: Double, b: Double, c: Double, d: Double): Double = hypot((c - a) * DEGREE, (d - b) * DEGREE * cos(Math.toRadians((a + c) / 2)))
    /** Richtung in Grad, 0 = Norden. */
    fun bearing(a: Double, b: Double, c: Double, d: Double) = Math.toDegrees(atan2((d - b) * cos(Math.toRadians((a + c) / 2)), c - a))
    /** -180 bis 180, rechts positiv. */
    fun turn(from: Double, to: Double) = ((to - from + 540) % 360 + 360) % 360 - 180

    /** Lotfusspunkt von p auf der Strecke a–b: Abstand in Metern und Anteil 0 bis 1. */
    fun foot(pLat: Double, pLon: Double, aLat: Double, aLon: Double, bLat: Double, bLon: Double): Pair<Double, Double> {
        val k = cos(Math.toRadians(pLat)) * DEGREE
        val x = (bLon - aLon) * k; val y = (bLat - aLat) * DEGREE
        val px = (pLon - aLon) * k; val py = (pLat - aLat) * DEGREE
        val t = if (x == 0.0 && y == 0.0) 0.0 else ((px * x + py * y) / (x * x + y * y)).coerceIn(0.0, 1.0)
        return hypot(px - t * x, py - t * y) to t
    }

    /** „Encoded polyline“, 5 Stellen: rund ein Meter genau. */
    fun encode(points: List<Pair<Double, Double>>): String = buildString {
        var a = 0L; var b = 0L
        fun put(v: Long) { var n = if (v < 0) (v shl 1).inv() else v shl 1; while (n >= 32) { append((32 or (n and 31).toInt()).plus(63).toChar()); n = n shr 5 }; append((n + 63).toInt().toChar()) }
        for ((lat, lon) in points) { val c = Math.round(lat * 1e5); val d = Math.round(lon * 1e5); put(c - a); put(d - b); a = c; b = d }
    }
    fun decode(text: String): List<Pair<Double, Double>> {
        val out = ArrayList<Pair<Double, Double>>(); var i = 0; var a = 0L; var b = 0L
        fun next(): Long { var v = 0L; var s = 0; while (true) { val c = text[i++].code - 63; v = v or ((c and 31).toLong() shl s); s += 5; if (c < 32) break }; return if (v and 1 != 0L) (v shr 1).inv() else v shr 1 }
        while (i < text.length) { a += next(); b += next(); out += a / 1e5 to b / 1e5 }
        return out
    }

    /** Lässt Punkte weg, die höchstens [tolerance] Meter neben der Linie liegen (Douglas-Peucker). Liefert die Nummern der übrigen. */
    fun simplify(lat: DoubleArray, lon: DoubleArray, from: Int, to: Int, tolerance: Double): List<Int> {
        if (to <= from) return listOf(from)
        val keep = BooleanArray(to - from + 1); keep[0] = true; keep[to - from] = true
        val open = ArrayDeque(listOf(from to to))
        while (open.isNotEmpty()) {
            val (a, b) = open.removeLast()
            var far = tolerance; var at = -1
            for (i in a + 1 until b) { val d = foot(lat[i], lon[i], lat[a], lon[a], lat[b], lon[b]).first; if (d > far) { far = d; at = i } }
            if (at >= 0) { keep[at - from] = true; open += a to at; open += at to b }
        }
        return keep.indices.filter { keep[it] }.map { it + from }
    }
}

/** Sätze für Uhr und Ansage, gleich für beide Rechner. */
object Words {
    fun distance(m: Double): String = when {
        m < 100 -> "${max(0, (m / 10).roundToInt() * 10)} m"
        m < 975 -> "${(m / 50).roundToInt() * 50} m"
        m < 9950 -> String.format(Locale.GERMANY, "%.1f km", m / 1000)
        else -> "${(m / 1000).roundToInt()} km"
    }
    fun spoken(m: Double): String = distance(m).replace(" km", " Kilometern").replace(" m", " Metern").replace("1,0 Kilometern", "einem Kilometer")
    fun turn(action: String, road: String): String {
        val what = when (action) {
            "left" -> "Links abbiegen"; "right" -> "Rechts abbiegen"
            "left_slight" -> "Leicht links"; "right_slight" -> "Leicht rechts"
            "left_sharp" -> "Scharf links"; "right_sharp" -> "Scharf rechts"
            "keep_left" -> "Links halten"; "keep_right" -> "Rechts halten"
            "uturn_left", "uturn_right" -> "Wenden"
            else -> "Geradeaus"
        }
        return if (road.isEmpty()) what else "$what, $road"
    }
    fun roundabout(exit: Int, road: String) = (if (exit > 0) "Im Kreisel $exit. Ausfahrt" else "In den Kreisel") + if (road.isEmpty()) "" else ", $road"
    fun arrive(name: String) = "Ziel: $name"
}

/** Suche und Route übers Internet, ohne Konto: Photon (komoot) und die OSRM-Server von FOSSGIS, beide mit Daten von OpenStreetMap. */
object Online {
    private const val SEARCH = "https://photon.komoot.io/api/"
    private const val ROUTE = "https://routing.openstreetmap.de/routed-"

    /** Der Standort geht nur auf etwa einen Kilometer gerundet mit, damit Nahes zuerst kommt. */
    fun search(text: String, near: Pair<Double, Double>?): List<Place> = places(Http.text(
        SEARCH + "?limit=12&lang=de&q=" + java.net.URLEncoder.encode(text, "UTF-8") + (near?.let { String.format(Locale.ROOT, "&lat=%.2f&lon=%.2f", it.first, it.second) } ?: "")))

    fun places(json: String): List<Place> {
        val all = JSONObject(json).getJSONArray("features")
        return (0 until all.length()).mapNotNull { i ->
            val f = all.getJSONObject(i); val p = f.getJSONObject("properties"); val at = f.getJSONObject("geometry").getJSONArray("coordinates")
            fun s(key: String) = p.optString(key).trim()
            val street = listOf(s("street"), s("housenumber")).filter { it.isNotEmpty() }.joinToString(" ")
            val town = listOf(s("postcode"), s("city").ifEmpty { s("county") }).filter { it.isNotEmpty() }.joinToString(" ")
            val name = s("name").ifEmpty { street }
            if (name.isEmpty()) return@mapNotNull null
            Place(name, listOf(street, town, s("country")).filter { it.isNotEmpty() && it != name }.distinct().joinToString(", "), at.getDouble(1), at.getDouble(0))
        }.distinctBy { it.name to it.detail }
    }

    fun route(from: Pair<Double, Double>, to: Place, by: Travel): Route = parse(Http.text(
        ROUTE + by.key + String.format(Locale.ROOT, "/route/v1/driving/%.6f,%.6f;%.6f,%.6f", from.second, from.first, to.lon, to.lat) + "?overview=false&steps=true&geometries=polyline"), to.name)

    fun parse(json: String, name: String): Route {
        val root = JSONObject(json)
        if (root.optString("code") != "Ok") throw Problem("Dorthin gibt es keine Route.")
        val route = root.getJSONArray("routes").getJSONObject(0)
        val lat = ArrayList<Double>(); val lon = ArrayList<Double>(); val turns = ArrayList<Turn>()
        val legs = route.getJSONArray("legs")
        for (l in 0 until legs.length()) {
            val steps = legs.getJSONObject(l).getJSONArray("steps")
            for (s in 0 until steps.length()) {
                val step = steps.getJSONObject(s)
                // Jeder Abschnitt beginnt dort, wo sein Hinweis gilt
                val points = Geo.decode(step.getString("geometry"))
                val start = points.firstOrNull() ?: continue
                val at = if (lat.isNotEmpty() && lat.last() == start.first && lon.last() == start.second) lat.lastIndex else lat.size
                for ((a, b) in points) if (lat.isEmpty() || lat.last() != a || lon.last() != b) { lat += a; lon += b }
                instruction(step)?.let { (action, text) -> turns += Turn(at, action, text) }
            }
        }
        if (lat.size < 2) { if (lat.isEmpty()) throw Problem("Dorthin gibt es keine Route."); lat += lat[0]; lon += lon[0] }
        turns += Turn(lat.lastIndex, "arrive", Words.arrive(name))
        return Route(lat.toDoubleArray(), lon.toDoubleArray(), turns, route.getDouble("duration"))
    }

    private fun instruction(step: JSONObject): Pair<String, String>? {
        val m = step.getJSONObject("maneuver")
        val type = m.optString("type"); val modifier = m.optString("modifier")
        val road = step.optString("name").ifEmpty { step.optString("ref") }
        val action = when (modifier) {
            "left" -> "left"; "right" -> "right"; "slight left" -> "left_slight"; "slight right" -> "right_slight"
            "sharp left" -> "left_sharp"; "sharp right" -> "right_sharp"; "uturn" -> "uturn_left"; else -> "continue"
        }
        return when (type) {
            "depart", "arrive", "notification", "exit roundabout", "exit rotary", "new name" -> null
            "roundabout", "rotary" -> "roundabout" to Words.roundabout(m.optInt("exit"), road)
            "fork", "merge", "on ramp", "off ramp" -> {
                val keep = when { "left" in modifier -> "keep_left"; "right" in modifier -> "keep_right"; else -> return null }
                keep to Words.turn(keep, road)
            }
            else -> if (action == "continue") null else action to Words.turn(action, road)
        }
    }
}

/** Verfolgt die Fahrt auf einer Route. Kennt weder Android noch die Uhr. */
class Guide(val route: Route, private val by: Travel) {
    /** [say]: jetzt ansagen, 2 = gleich abbiegen, 1 = Vorwarnung, 0 = nichts. */
    data class Step(val turn: Turn, val toTurn: Double, val left: Double, val seconds: Double, val say: Int, val lost: Boolean, val arrived: Boolean)

    var done = 0.0; private set
    private var misses = 0
    private val said = HashMap<Int, Int>()       // je Abbiegung, was schon angesagt ist

    private fun nearest(lat: Double, lon: Double, from: Double, to: Double): Pair<Double, Double> {
        var best = Double.MAX_VALUE; var at = done
        for (i in 1 until route.lat.size) {
            if (route.along[i] < from) continue
            if (route.along[i - 1] > to) break
            val (d, t) = Geo.foot(lat, lon, route.lat[i - 1], route.lon[i - 1], route.lat[i], route.lon[i])
            if (d < best) { best = d; at = route.along[i - 1] + t * (route.along[i] - route.along[i - 1]) }
        }
        return best to at
    }

    fun move(lat: Double, lon: Double, accuracy: Double): Step {
        val limit = max(if (by == Travel.CAR) 45.0 else 35.0, min(accuracy * 1.5, 80.0))
        // Zuerst in der Nähe suchen: Führt die Route zweimal durch dieselbe Strasse, springt sie sonst
        var (off, at) = nearest(lat, lon, done - 60, done + 400)
        if (off > limit) { val all = nearest(lat, lon, 0.0, route.meters); if (all.first <= limit) { off = all.first; at = all.second } }
        if (off <= limit) { misses = 0; done = at } else misses++
        return step(misses >= 3)
    }

    fun step(lost: Boolean = false): Step {
        val left = route.meters - done
        val i = route.turns.indexOfFirst { route.along[it.at] > done }.let { if (it < 0) route.turns.lastIndex else it }
        val turn = route.turns[i]
        val to = max(0.0, route.along[turn.at] - done)
        val before = said[i] ?: 0
        // Kurz nach der letzten Abbiegung reicht eine Ansage
        val level = if (lost) 0 else if (to <= by.now) 2 else if (to <= by.near && to > by.now * 1.5) 1 else 0
        if (level > before) said[i] = level
        return Step(turn, to, left, if (route.meters > 0) route.seconds * left / route.meters else 0.0, if (level > before) level else 0, lost, !lost && left <= by.arrive)
    }

    /** Die Linie für die Uhr: bis [AHEAD] Meter voraus genau, der Rest grob, zusammen höchstens [max] Zeichen in der Zeile. */
    fun line(max: Int = Protocol.MAX_LINE - 200): String {
        val first = route.along.indexOfLast { it <= done - 300 }.coerceAtLeast(0)
        val middle = route.along.indexOfFirst { it > done + AHEAD }.let { if (it < 0) route.lat.lastIndex else it }
        var fine = 3.0; var coarse = 20.0
        while (true) {
            val points = Geo.simplify(route.lat, route.lon, first, middle, fine) + Geo.simplify(route.lat, route.lon, middle, route.lat.lastIndex, coarse).drop(1)
            val text = Geo.encode(points.map { route.lat[it] to route.lon[it] })
            if (Protocol.quote(text).length <= max) return text
            coarse *= 1.6
            if (coarse > 400) fine *= 1.5
        }
    }
    companion object { const val AHEAD = 12_000.0 }
}
