package io.github.blackberry5155.smartwatch

import android.util.JsonReader
import java.io.*
import java.util.PriorityQueue
import java.util.zip.GZIPInputStream
import java.util.zip.GZIPOutputStream
import kotlin.math.*

/** Ein Kartenfeld von rund 11 auf 11 Kilometern. */
data class Cell(val y: Int, val x: Int) {
    val south get() = y * HIGH; val west get() = x * WIDE
    val file get() = "${y}_$x.str"
    companion object {
        const val HIGH = 0.1; const val WIDE = 0.15
        fun at(lat: Double, lon: Double) = Cell(floor(lat / HIGH).toInt(), floor(lon / WIDE).toInt())
        fun of(file: String) = Regex("(-?\\d+)_(-?\\d+)\\.str").matchEntire(file)?.let { Cell(it.groupValues[1].toInt(), it.groupValues[2].toInt()) }
        /** Alle Felder im Umkreis, die nächsten zuerst. */
        fun around(lat: Double, lon: Double, km: Double): List<Cell> {
            val dy = km * 1000 / Geo.DEGREE; val dx = dy / cos(Math.toRadians(lat))
            val a = at(lat - dy, lon - dx); val b = at(lat + dy, lon + dx); val here = at(lat, lon)
            return (a.y..b.y).flatMap { y -> (a.x..b.x).map { Cell(y, it) } }.sortedBy { abs(it.y - here.y) + abs(it.x - here.x) }
        }
    }
}

/** Die Strassen eines Felds. Ein Weg: [car], [bike], [foot] sind km/h für den Vergleich, 0 = nicht erlaubt. */
class Streets(val ids: LongArray, val lat: IntArray, val lon: IntArray, val ways: List<Way>, val bans: List<Ban>, val spots: List<Spot>) {
    class Way(val id: Long, val name: String, val car: Int, val bike: Int, val foot: Int, val flags: Int, val rank: Int, val nodes: IntArray) {
        fun speed(by: Travel) = when (by) { Travel.CAR -> car; Travel.BIKE -> bike; Travel.FOOT -> foot }
        /** 1 = vorwärts, 2 = rückwärts */
        fun ways(by: Travel) = when (by) { Travel.CAR -> flags and 3; Travel.BIKE -> flags shr 2 and 3; Travel.FOOT -> 3 }
        val roundabout get() = flags and ROUND != 0
    }
    /** Abbiegeverbot; [only]: nur dorthin. */
    class Ban(val from: Long, val via: Long, val to: Long, val only: Boolean)
    class Spot(val name: String, val kind: Int, val lat: Int, val lon: Int)     // kind: 3 Ort, 2 Ortsteil, 1 Haltestelle oder Laden

    fun write(out: OutputStream) = DataOutputStream(BufferedOutputStream(GZIPOutputStream(out))).use { o ->
        o.writeInt(VERSION); o.writeInt(ids.size)
        for (i in ids.indices) { o.writeLong(ids[i]); o.writeInt(lat[i]); o.writeInt(lon[i]) }
        o.writeInt(ways.size)
        for (w in ways) { o.writeLong(w.id); o.writeUTF(w.name); o.writeByte(w.car); o.writeByte(w.bike); o.writeByte(w.foot); o.writeByte(w.flags); o.writeByte(w.rank); o.writeInt(w.nodes.size); w.nodes.forEach(o::writeInt) }
        o.writeInt(bans.size); for (b in bans) { o.writeLong(b.from); o.writeLong(b.via); o.writeLong(b.to); o.writeBoolean(b.only) }
        o.writeInt(spots.size); for (s in spots) { o.writeUTF(s.name); o.writeByte(s.kind); o.writeInt(s.lat); o.writeInt(s.lon) }
    }

    companion object {
        private const val VERSION = 1
        const val ROUND = 16
        private const val ROADS = "motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary|tertiary_link|unclassified|residential|living_street|road|service|pedestrian|track|cycleway|path|footway|bridleway|steps"

        fun query(c: Cell): String {
            val box = String.format(java.util.Locale.ROOT, "(%.3f,%.3f,%.3f,%.3f)", c.south, c.west, c.south + Cell.HIGH, c.west + Cell.WIDE)
            return "[out:json][timeout:120];way[highway~\"^($ROADS)$\"][area!=yes]$box->.w;.w out body qt;node(w.w);out skel qt;" +
                "rel[type=restriction]$box;out body qt;" +
                "(node[place~\"^(city|town|village|hamlet|suburb|quarter|neighbourhood)$\"][name]$box;node[railway~\"^(station|halt|tram_stop)$\"][name]$box;" +
                "node[~\"^(amenity|shop|tourism)$\"~\".\"][name]$box;);out body qt;"
        }

        fun read(input: InputStream): Streets = DataInputStream(BufferedInputStream(GZIPInputStream(input))).use { i ->
            if (i.readInt() != VERSION) throw IOException("andere Fassung")
            val n = i.readInt(); val ids = LongArray(n); val lat = IntArray(n); val lon = IntArray(n)
            for (k in 0 until n) { ids[k] = i.readLong(); lat[k] = i.readInt(); lon[k] = i.readInt() }
            val ways = List(i.readInt()) { Way(i.readLong(), i.readUTF(), i.readUnsignedByte(), i.readUnsignedByte(), i.readUnsignedByte(), i.readUnsignedByte(), i.readUnsignedByte(), IntArray(i.readInt()) { _ -> i.readInt() }) }
            val bans = List(i.readInt()) { Ban(i.readLong(), i.readLong(), i.readLong(), i.readBoolean()) }
            Streets(ids, lat, lon, ways, bans, List(i.readInt()) { Spot(i.readUTF(), i.readByte().toInt(), i.readInt(), i.readInt()) })
        }

        /** Antwort von Overpass. Gelesen wird stückweise, die Antwort kann viele Megabyte haben. */
        fun parse(reader: Reader): Streets {
            class Raw(val id: Long, val tags: Map<String, String>, val nodes: LongArray)
            val raw = ArrayList<Raw>(); val bans = ArrayList<Ban>(); val spots = ArrayList<Spot>()
            var ids = LongArray(1 shl 14); var lat = IntArray(1 shl 14); var lon = IntArray(1 shl 14); var n = 0
            var whole = false; var trouble: String? = null
            JsonReader(reader).use { j ->
                j.beginObject()
                while (j.hasNext()) when (j.nextName()) {
                    "remark" -> trouble = j.nextString()          // zum Beispiel: Zeit abgelaufen, dann fehlt der Rest
                    "elements" -> {
                        whole = true
                        j.beginArray()
                        while (j.hasNext()) {
                            var type = ""; var id = 0L; var a = 0.0; var b = 0.0
                            val tags = HashMap<String, String>(); val nodes = ArrayList<Long>(); val members = ArrayList<Triple<String, Long, String>>()
                            j.beginObject()
                            while (j.hasNext()) when (j.nextName()) {
                                "type" -> type = j.nextString()
                                "id" -> id = j.nextLong()
                                "lat" -> a = j.nextDouble()
                                "lon" -> b = j.nextDouble()
                                "nodes" -> { j.beginArray(); while (j.hasNext()) nodes += j.nextLong(); j.endArray() }
                                "tags" -> { j.beginObject(); while (j.hasNext()) tags[j.nextName()] = j.nextString(); j.endObject() }
                                "members" -> {
                                    j.beginArray()
                                    while (j.hasNext()) {
                                        var t = ""; var r = 0L; var role = ""
                                        j.beginObject(); while (j.hasNext()) when (j.nextName()) { "type" -> t = j.nextString(); "ref" -> r = j.nextLong(); "role" -> role = j.nextString(); else -> j.skipValue() }; j.endObject()
                                        members += Triple(t, r, role)
                                    }
                                    j.endArray()
                                }
                                else -> j.skipValue()
                            }
                            j.endObject()
                            when (type) {
                                "way" -> if (nodes.size > 1) raw += Raw(id, tags, nodes.toLongArray())
                                "node" -> if (tags["name"] != null && ("place" in tags || "railway" in tags || "amenity" in tags || "shop" in tags || "tourism" in tags)) {
                                    val kind = when (tags["place"]) { null -> 1; "city", "town", "village" -> 3; else -> 2 }
                                    spots += Spot(short(tags["name"]!!), kind, fixed(a), fixed(b))
                                } else {
                                    if (n == ids.size) { ids = ids.copyOf(n * 2); lat = lat.copyOf(n * 2); lon = lon.copyOf(n * 2) }
                                    ids[n] = id; lat[n] = fixed(a); lon[n++] = fixed(b)
                                }
                                "relation" -> {
                                    val what = tags["restriction"].orEmpty()
                                    val from = members.filter { it.third == "from" }; val to = members.filter { it.third == "to" }; val via = members.filter { it.third == "via" }
                                    if (via.size == 1 && via[0].first == "node" && "motorcar" !in tags["except"].orEmpty())
                                        for (f in from) for (t in to) if (what.startsWith("no_") || what.startsWith("only_")) bans += Ban(f.second, via[0].second, t.second, what.startsWith("only_"))
                                }
                            }
                        }
                        j.endArray()
                    }
                    else -> j.skipValue()
                }
                j.endObject()
            }
            if (!whole || trouble != null) throw IOException("unvollständig")
            val order = (0 until n).sortedBy { ids[it] }
            val sorted = LongArray(n) { ids[order[it]] }
            val ways = raw.mapNotNull { r ->
                val k = IntArray(r.nodes.size) { sorted.binarySearch(r.nodes[it]) }.filter { it >= 0 }.toIntArray()
                if (k.size > 1) way(r.id, r.tags, k) else null
            }
            return Streets(sorted, IntArray(n) { lat[order[it]] }, IntArray(n) { lon[order[it]] }, ways, bans, spots)
        }
        private fun fixed(v: Double) = (v * 1e6).roundToInt()
        private fun short(s: String) = Protocol.watchName(s).take(80)

        fun way(id: Long, t: Map<String, String>, nodes: IntArray): Way? {
            val kind = t["highway"].orEmpty().removeSuffix("_link")
            val closed = setOf("no", "private", "agricultural", "forestry", "delivery", "customers", "emergency")
            fun barred(vararg keys: String) = keys.firstNotNullOfOrNull { t[it] }?.let { it in closed } ?: false       // das genauste Verbot gilt
            var car = when (kind) { "motorway" -> 105; "trunk" -> 85; "primary" -> 60; "secondary" -> 55; "tertiary" -> 47; "unclassified", "road" -> 38; "residential" -> 28; "living_street" -> 10; "service" -> 14; else -> 0 }
            val most = t["maxspeed"].orEmpty().let { m -> Regex("^\\d+").find(m)?.value?.toIntOrNull()?.let { if ("mph" in m) it * 16 / 10 else it } }
            if (car > 0 && most != null && most > 0) car = min(max(car, if (kind == "service") 0 else most * 6 / 10), max(5, most * 9 / 10))
            if (car > 0 && t["highway"]!!.endsWith("_link")) car = min(car, 55)
            if (car == 0 && (t["motor_vehicle"] == "yes" || t["motorcar"] == "yes")) car = 10
            if (barred("motorcar", "motor_vehicle", "vehicle", "access")) car = 0
            val cycle = t["bicycle"] in setOf("yes", "designated", "permissive")
            var bike = when (kind) {
                "cycleway" -> 19; "residential", "living_street", "unclassified", "road" -> 17; "tertiary" -> 16; "service" -> 15; "secondary" -> 13; "primary" -> 10
                "track" -> 12; "path" -> if (cycle) 16 else 8; "footway", "pedestrian", "bridleway" -> if (cycle) 13 else 0; else -> 0
            }
            if (bike in 1..18 && t.any { (k, v) -> k.startsWith("cycleway") && v in setOf("lane", "track") }) bike = 18
            if (t["surface"] in setOf("gravel", "ground", "dirt", "grass", "sand", "mud")) bike = bike * 7 / 10
            if (t["bicycle"] == "dismount" || barred("bicycle", "vehicle", "access") || t["motorroad"] == "yes") bike = 0
            var foot = when (kind) { "motorway", "trunk" -> 0; "primary" -> 3; "secondary" -> 4; "steps" -> 3; else -> 5 }
            if (foot in 3..4 && t["sidewalk"] in setOf("both", "left", "right", "yes")) foot = 5
            if (kind == "trunk" && t["sidewalk"] in setOf("both", "left", "right", "yes")) foot = 3
            if (barred("foot", "access") || t["motorroad"] == "yes") foot = 0
            val round = t["junction"] in setOf("roundabout", "circular")
            val one = when (t["oneway"]) { "yes", "1", "true" -> 1; "-1", "reverse" -> 2; "no" -> 3; else -> if (round || kind == "motorway") 1 else 3 }
            val against = t["oneway:bicycle"] == "no" || t.any { (k, v) -> k.startsWith("cycleway") && v.startsWith("opposite") }
            if (car == 0 && bike == 0 && foot == 0) return null
            val rank = listOf("motorway", "trunk", "primary", "secondary", "tertiary", "unclassified", "road", "residential", "living_street", "pedestrian", "cycleway", "service", "track", "path", "footway", "bridleway", "steps").indexOf(kind).coerceAtLeast(0)
            return Way(id, short(t["name"] ?: t["ref"] ?: ""), car, bike, foot, one or ((if (against) 3 else one) shl 2) or (if (round) ROUND else 0), rank, nodes)
        }
    }
}

/** Mehrere Felder zu einem Netz verbunden. */
class Network(parts: List<Streets>, private val by: Travel) {
    private val ids: LongArray
    private val lat: IntArray
    private val lon: IntArray
    private val ways = ArrayList<Streets.Way>()
    private val from: IntArray; private val to: IntArray; private val road: IntArray     // eine Kante je erlaubter Richtung
    private val first: IntArray                                                          // erste Kante, die an diesem Punkt beginnt
    private val bans = HashMap<Long, MutableList<Streets.Ban>>()

    init {
        val all = LongArray(parts.sumOf { it.ids.size }); var n = 0
        for (p in parts) { p.ids.copyInto(all, n); n += p.ids.size }
        all.sort()
        var m = 0
        for (i in all.indices) if (i == 0 || all[i] != all[i - 1]) all[m++] = all[i]
        ids = all.copyOf(m); lat = IntArray(m); lon = IntArray(m)
        val seen = HashSet<Long>()
        val a = Ints(); val b = Ints(); val w = Ints()
        for (p in parts) {
            val map = IntArray(p.ids.size) { ids.binarySearch(p.ids[it]) }
            for (i in map.indices) { lat[map[i]] = p.lat[i]; lon[map[i]] = p.lon[i] }
            for (way in p.ways) {
                if (way.speed(by) == 0 || !seen.add(way.id)) continue
                val k = ways.size; ways += way
                val dir = way.ways(by)
                for (i in 1 until way.nodes.size) {
                    val u = map[way.nodes[i - 1]]; val v = map[way.nodes[i]]
                    if (u == v) continue
                    if (dir and 1 != 0) { a += u; b += v; w += k }
                    if (dir and 2 != 0) { a += v; b += u; w += k }
                }
            }
            if (by == Travel.CAR) for (x in p.bans) bans.getOrPut(x.via) { ArrayList() } += x
        }
        // nach Anfangspunkt ordnen
        first = IntArray(m + 1)
        for (i in 0 until a.size) first[a[i] + 1]++
        for (i in 0 until m) first[i + 1] += first[i]
        val next = first.copyOf(); from = IntArray(a.size); to = IntArray(a.size); road = IntArray(a.size)
        for (i in 0 until a.size) { val at = next[a[i]]++; from[at] = a[i]; to[at] = b[i]; road[at] = w[i] }
    }
    private class Ints { var size = 0; private var data = IntArray(1 shl 14); operator fun plusAssign(v: Int) { if (size == data.size) data = data.copyOf(size * 2); data[size++] = v }; operator fun get(i: Int) = data[i] }

    private fun la(i: Int) = lat[i] / 1e6
    private fun lo(i: Int) = lon[i] / 1e6
    private fun length(e: Int) = Geo.meters(la(from[e]), lo(from[e]), la(to[e]), lo(to[e]))
    private fun cost(e: Int) = length(e) * 3.6 / ways[road[e]].speed(by)

    private class Snap(val edge: Int, val part: Double, val lat: Double, val lon: Double)
    private fun snap(pLat: Double, pLon: Double): Snap? {
        var best = FAR; var found: Snap? = null
        val band = FAR / Geo.DEGREE * 1e6
        for (e in from.indices) {
            val u = from[e]; val v = to[e]
            if (min(lat[u], lat[v]) - band > pLat * 1e6 || max(lat[u], lat[v]) + band < pLat * 1e6) continue
            val (d, t) = Geo.foot(pLat, pLon, la(u), lo(u), la(v), lo(v))
            if (d < best) { best = d; found = Snap(e, t, la(u) + t * (la(v) - la(u)), lo(u) + t * (lo(v) - lo(u))) }
        }
        return found
    }
    private fun back(e: Int): Int { for (k in first[to[e]] until first[to[e] + 1]) if (to[k] == from[e] && road[k] == road[e]) return k; return -1 }
    private fun banned(e: Int, k: Int): Boolean {
        val here = bans[ids[to[e]]] ?: return false
        val a = ways[road[e]].id; val b = ways[road[k]].id
        return here.any { !it.only && it.from == a && it.to == b } || here.any { it.only && it.from == a }.let { only -> only && here.none { it.only && it.from == a && it.to == b } }
    }

    fun route(start: Pair<Double, Double>, goal: Place): Route? {
        val s = snap(start.first, start.second) ?: throw Problem("In deiner Nähe ist keine Strasse gespeichert.")
        val g = snap(goal.lat, goal.lon) ?: throw Problem("Beim Ziel ist keine Strasse gespeichert.")
        val fastest = when (by) { Travel.CAR -> 120; Travel.BIKE -> 19; Travel.FOOT -> 5 } / 3.6
        fun rest(n: Int) = Geo.meters(la(n), lo(n), g.lat, g.lon) / fastest
        // Gesucht wird über Kanten statt Punkte, sonst liessen sich Abbiegeverbote nicht beachten
        val cost = FloatArray(from.size) { Float.MAX_VALUE }; val before = IntArray(from.size) { -1 }; val closed = BooleanArray(from.size)
        val open = PriorityQueue<Pair<Float, Int>>(1024, compareBy { it.first })
        val gBack = back(g.edge); val sBack = back(s.edge)
        var best = Double.MAX_VALUE; var last = -2; var end = -1          // last: letzte ganze Kante, -1 = Start und Ziel auf derselben
        fun begin(e: Int, part: Double) {
            val c = cost(e)
            for ((goalEdge, goalPart) in listOf(g.edge to g.part, gBack to 1 - g.part)) if (goalEdge == e && goalPart >= part && (goalPart - part) * c < best) { best = (goalPart - part) * c; last = -1; end = e }
            cost[e] = ((1 - part) * c).toFloat()
            open += (cost[e] + rest(to[e]).toFloat()) to e
        }
        begin(s.edge, s.part); if (sBack >= 0) begin(sBack, 1 - s.part)
        while (open.isNotEmpty()) {
            val (f, e) = open.poll()!!
            if (f >= best) break
            if (closed[e]) continue
            closed[e] = true
            val n = to[e]
            val alone = first[n + 1] - first[n] <= 1
            for (k in first[n] until first[n + 1]) {
                val uturn = to[k] == from[e]
                if (uturn && !alone) continue
                if (by == Travel.CAR && banned(e, k)) continue
                val c = cost[e] + (if (uturn) 60f else if (by == Travel.CAR && road[k] != road[e]) 3f else 0f)
                if (k == g.edge && c + g.part * cost(k) < best) { best = c + g.part * cost(k); last = e; end = k }
                if (k == gBack && c + (1 - g.part) * cost(k) < best) { best = c + (1 - g.part) * cost(k); last = e; end = k }
                val total = (c + cost(k)).toFloat()
                if (!closed[k] && total < cost[k]) { cost[k] = total; before[k] = e; open += (total + rest(to[k]).toFloat()) to k }
            }
        }
        if (last == -2) return null
        val edges = ArrayList<Int>()
        if (last >= 0) { var e = last; while (e >= 0) { edges += e; e = before[e] }; edges.reverse() }
        edges += end
        return build(s, g, edges, goal.name)
    }

    private fun build(s: Snap, g: Snap, edges: List<Int>, name: String): Route {
        val a = ArrayList<Double>(); val b = ArrayList<Double>()
        a += s.lat; b += s.lon
        for (e in edges.dropLast(1)) { a += la(to[e]); b += lo(to[e]) }
        a += g.lat; b += g.lon
        // edges[i] führt zu Punkt i + 1
        val lats = a.toDoubleArray(); val lons = b.toDoubleArray()
        val turns = ArrayList<Turn>()
        fun heading(i: Int, step: Int): Double {                            // Richtung über rund 15 Meter, ein kurzer Knick zählt nicht
            var k = i; var d = 0.0
            while (k + step in lats.indices && d < 15) { d += Geo.meters(lats[k], lons[k], lats[k + step], lons[k + step]); k += step }
            return if (step > 0) Geo.bearing(lats[i], lons[i], lats[k], lons[k]) else Geo.bearing(lats[k], lons[k], lats[i], lons[i])
        }
        var i = 0
        while (i < edges.size - 1) {
            val e = edges[i]; val k = edges[i + 1]; val node = to[e]; val at = i + 1
            val old = ways[road[e]]; val new = ways[road[k]]
            i++
            if (new.roundabout && !old.roundabout) {
                var exit = 0; var j = at
                while (j < edges.size && ways[road[edges[j]]].roundabout) {
                    val n = to[edges[j]]
                    if ((first[n] until first[n + 1]).any { !ways[road[it]].roundabout }) exit++
                    j++
                }
                val out = if (j < edges.size) ways[road[edges[j]]].name else { exit = 0; "" }
                turns += Turn(at, "roundabout", Words.roundabout(exit, out))
                i = max(i, j)
                continue
            }
            val others = (first[node] until first[node + 1]).filter { it != k && to[it] != from[e] }
            val back = to[k] == from[e]
            if (others.isEmpty() && !back) continue                         // nur eine Kurve
            val angle = Geo.turn(heading(at, -1), heading(at, 1))
            fun sharp(x: Int) = Geo.turn(heading(at, -1), Geo.bearing(la(node), lo(node), la(to[x]), lo(to[x])))
            val side = if (angle < 0) "left" else "right"
            val action = when {
                back || abs(angle) > 165 -> "uturn_left"
                abs(angle) > 125 -> side + "_sharp"
                abs(angle) > 55 -> side
                abs(angle) > 28 -> if (old.name.isNotEmpty() && old.name == new.name && others.all { ways[road[it]].rank > new.rank && abs(sharp(it)) > abs(angle) }) null else side + "_slight"
                // geradeaus: nur etwas sagen, wenn ein ebenbürtiger Weg fast gleich weiterführt
                else -> others.filter { ways[road[it]].rank <= new.rank + 1 && abs(sharp(it)) < 40 }.minByOrNull { abs(sharp(it)) }?.let { if (sharp(it) > angle) "keep_left" else "keep_right" }
            }
            if (action != null) turns += Turn(at, action, Words.turn(action, new.name))
        }
        turns += Turn(lats.lastIndex, "arrive", Words.arrive(name))
        // Die Vorlieben oben verzerren beim Fahrrad und zu Fuss die Zeit, darum hier mit üblichem Tempo
        val metres = (1 until lats.size).sumOf { Geo.meters(lats[it - 1], lons[it - 1], lats[it], lons[it]) }
        val seconds = when (by) {
            Travel.CAR -> edges.indices.sumOf { Geo.meters(lats[it], lons[it], lats[it + 1], lons[it + 1]) * 3.6 / ways[road[edges[it]]].car } + turns.size * 5
            Travel.BIKE -> metres / (16 / 3.6)
            Travel.FOOT -> metres / (4.8 / 3.6)
        }
        return Route(lats, lons, turns, seconds)
    }
    private companion object { const val FAR = 600.0 }      // so weit darf die nächste Strasse weg sein
}

/** Die gespeicherten Felder am Handy. */
class StreetStore(private val dir: File) {
    val cells: Set<Cell> get() = dir.list().orEmpty().mapNotNull(Cell::of).toSet()
    val bytes: Long get() = dir.listFiles().orEmpty().sumOf { it.length() }
    fun clear() { dir.listFiles().orEmpty().forEach { it.delete() } }
    fun save(c: Cell, s: Streets) {
        dir.mkdirs()
        val temp = File(dir, c.file + ".neu")
        temp.outputStream().use(s::write)
        if (!temp.renameTo(File(dir, c.file))) { temp.delete(); throw IOException("nicht gespeichert") }
    }
    private fun load(c: Cell) = runCatching { File(dir, c.file).inputStream().use(Streets::read) }.onFailure { Log.add("Karte: Feld unlesbar"); File(dir, c.file).delete() }.getOrNull()

    /** null: keine Verbindung in den gespeicherten Strassen. */
    fun route(from: Pair<Double, Double>, to: Place, by: Travel): Route? {
        val have = cells
        val a = Cell.at(from.first, from.second); val b = Cell.at(to.lat, to.lon)
        if (a !in have || b !in have) throw Problem(if (a in have) "Das Ziel liegt ausserhalb der gespeicherten Karte." else "Für deinen Standort ist keine Karte gespeichert.")
        // zuerst nur ein Streifen zwischen Start und Ziel, dann mit mehr Umweg
        var tried = emptySet<Cell>()
        for (km in intArrayOf(12, 35)) {
            val want = have.filter { Geo.foot(it.south + Cell.HIGH / 2, it.west + Cell.WIDE / 2, from.first, from.second, to.lat, to.lon).first < km * 1000 }.toSet() + a + b
            if (want == tried) break
            if (want.size > MOST) { if (tried.isEmpty()) throw Problem(LONG) else break }
            tried = want
            try { Network(want.mapNotNull(::load), by).route(from, to)?.let { return it } }
            catch (e: OutOfMemoryError) { Log.add("Karte: zu wenig Speicher, ${want.size} Felder"); throw Problem(LONG) }
        }
        return null
    }

    /** Orte, Haltestellen, Läden und Strassen. Alle Wörter müssen im Namen oder im nächsten Ort vorkommen. */
    fun search(text: String, near: Pair<Double, Double>?): List<Place> {
        fun plain(s: String) = java.text.Normalizer.normalize(s.lowercase().replace("ß", "ss"), java.text.Normalizer.Form.NFD).replace(Regex("\\p{M}+"), "").replace("str.", "strasse")
        val words = plain(text).split(' ', ',').filter { it.isNotEmpty() }
        if (words.isEmpty()) return emptyList()
        class Hit(val place: Place, val score: Double)
        val hits = ArrayList<Hit>()
        for (c in cells) {
            val s = load(c) ?: continue
            val towns = s.spots.filter { it.kind == 3 }
            fun town(la: Int, lo: Int) = towns.minByOrNull { Geo.meters(la / 1e6, lo / 1e6, it.lat / 1e6, it.lon / 1e6) }?.name.orEmpty()
            fun add(name: String, la: Int, lo: Int, kind: Int) {
                val own = plain(name)
                if (words.none { it in own }) return
                val at = town(la, lo)
                val both = own + " " + plain(at)
                if (!words.all { it in both }) return
                val far = near?.let { Geo.meters(it.first, it.second, la / 1e6, lo / 1e6) / 1000 } ?: 0.0
                hits += Hit(Place(name, if (at == name) "Ort" else at, la / 1e6, lo / 1e6), (if (own == words.joinToString(" ")) 0.0 else if (own.startsWith(words[0])) 10.0 else 20.0) - kind * 5 + far / 2)
            }
            for (p in s.spots) add(p.name, p.lat, p.lon, p.kind)
            for (w in s.ways.filter { it.name.isNotEmpty() }.distinctBy { it.name }) { val m = w.nodes[w.nodes.size / 2]; add(w.name, s.lat[m], s.lon[m], 0) }
        }
        return hits.sortedBy { it.score }.map { it.place }.distinctBy { it.name to it.detail }.take(12)
    }
    private companion object { const val MOST = 70; const val LONG = "Die Strecke ist für das Rechnen ohne Internet zu lang." }
}

/** Holt Felder von Overpass, einem freien Dienst von OpenStreetMap. Immer nur eines aufs Mal. */
object Overpass {
    private const val URL = "https://overpass-api.de/api/interpreter"
    class Busy : IOException("besetzt")
    fun load(c: Cell): Streets {
        val h = java.net.URL(URL).openConnection() as java.net.HttpURLConnection
        h.connectTimeout = 15_000; h.readTimeout = 150_000; h.doOutput = true
        h.setRequestProperty("User-Agent", "SmartWatch-App")
        try {
            h.outputStream.use { it.write(("data=" + java.net.URLEncoder.encode(Streets.query(c), "UTF-8")).toByteArray()) }
            if (h.responseCode == 429 || h.responseCode == 504) throw Busy()
            if (h.responseCode != 200) throw IOException("Der Server meldet ${h.responseCode}.")
            return h.inputStream.bufferedReader().use(Streets::parse)
        } finally { h.disconnect() }
    }
}
