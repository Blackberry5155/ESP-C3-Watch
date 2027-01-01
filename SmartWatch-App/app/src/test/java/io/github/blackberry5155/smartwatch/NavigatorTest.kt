package io.github.blackberry5155.smartwatch

import android.app.Application
import android.content.Context
import androidx.test.core.app.ApplicationProvider
import kotlinx.coroutines.*
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import java.io.File
import java.io.IOException
import java.io.StringReader

@RunWith(RobolectricTestRunner::class)
class NavigatorTest {
    private val app: Application = ApplicationProvider.getApplicationContext()

    // Ein Dorf als Gitter: Punkt (Zeile r, Spalte c) hat die Nummer r*100+c, rund 100 m Abstand
    private fun la(r: Double) = 47.02 + r * 0.0009
    private fun lo(c: Double) = 8.02 + c * 0.0013
    private fun spot(r: Double, c: Double, name: String = "Ziel") = Place(name, "", la(r), lo(c))
    private fun at(r: Double, c: Double) = la(r) to lo(c)
    private val extra = mutableListOf<String>()
    private fun way(id: Int, tags: String, vararg n: Int) = """{"type":"way","id":$id,"nodes":[${n.joinToString(",")}],"tags":{$tags}}"""
    private fun town(vararg ways: String): Streets {
        val nodes = (0..9).flatMap { r -> (0..9).map { c -> """{"type":"node","id":${r * 100 + c},"lat":${la(r.toDouble())},"lon":${lo(c.toDouble())}}""" } }
        return Streets.parse(StringReader("""{"version":0.6,"elements":[${(ways.toList() + nodes + extra).joinToString(",")}]}"""))
    }
    private val main = way(1, "\"highway\":\"secondary\",\"name\":\"Hauptstrasse\"", 0, 1, 2, 3, 4)
    private val north = way(2, "\"highway\":\"residential\",\"name\":\"Nordweg\"", 2, 102, 202)
    private val south = way(3, "\"highway\":\"residential\",\"name\":\"Ostgasse\"", 4, 104, 204, 203, 202)
    private fun net(s: Streets, by: Travel = Travel.CAR) = Network(listOf(s), by)
    private fun Route.say() = turns.map { it.action + ":" + it.text }

    @Test fun `Linie hin und zurück`() {
        assertEquals("_p~iF~ps|U_ulLnnqC_mqNvxq`@", Geo.encode(listOf(38.5 to -120.2, 40.7 to -120.95, 43.252 to -126.453)))
        assertEquals(listOf(38.5 to -120.2, 40.7 to -120.95, 43.252 to -126.453), Geo.decode("_p~iF~ps|U_ulLnnqC_mqNvxq`@"))
        assertEquals(111195.0, Geo.meters(47.0, 8.0, 48.0, 8.0), 1.0); assertEquals(90.0, Geo.bearing(0.0, 0.0, 0.0, 1.0), .01); assertEquals(-90.0, Geo.turn(10.0, 280.0), .01)
        assertEquals(listOf(0, 2, 4), Geo.simplify(doubleArrayOf(.0, .0, .0, .001, .002), doubleArrayOf(.0, .001, .002, .002, .002), 0, 4, 3.0))
        assertEquals(listOf("30 m", "250 m", "1,2 km", "12 km"), listOf(28.0, 262.0, 1234.0, 12400.0).map(Words::distance)); assertEquals("1,2 Kilometern", Words.spoken(1234.0)); assertEquals("250 Metern", Words.spoken(262.0))
    }
    @Test fun `Abbiegen auf gespeicherten Strassen`() {
        val s = town(main, north, south)
        val r = net(s).route(at(0.0, 0.2), spot(2.0, 2.0))!!
        assertEquals(listOf("left:Links abbiegen, Nordweg", "arrive:Ziel: Ziel"), r.say())
        assertEquals(380.0, r.meters, 20.0); assertTrue(r.seconds in 25.0..80.0)
        // gespeichert und wieder gelesen, und zwei Felder mit gemeinsamen Punkten
        val f = File.createTempFile("netz", "y"); f.outputStream().use(s::write); val again = f.inputStream().use(Streets::read)
        assertEquals(r.say(), net(again).route(at(0.0, 0.2), spot(2.0, 2.0))!!.say())
        assertEquals(r.meters, Network(listOf(town(main), town(main, north)), Travel.CAR).route(at(0.0, 0.2), spot(2.0, 2.0))!!.meters, .1)
        // dieselbe Strasse, vor und zurück
        assertEquals(1, net(s).route(at(0.0, 1.2), spot(0.0, 1.8))!!.turns.size); assertEquals(60.0, net(s).route(at(0.0, 1.8), spot(0.0, 1.2))!!.meters, 8.0)
        assertNull(net(town(main, way(9, "\"highway\":\"residential\"", 900, 901))).route(at(0.0, 0.0), spot(9.0, 0.5)))
        assertThrows(Problem::class.java) { net(s).route(at(0.0, 0.0), spot(9.0, 9.0)) }
    }
    @Test fun `Einbahn, Abbiegeverbot und Fahrverbot`() {
        fun gone(r: Route) = r.meters > 600                                             // der Umweg über die Ostgasse
        val closed = way(2, "\"highway\":\"residential\",\"name\":\"Nordweg\",\"oneway\":\"-1\",\"oneway:bicycle\":\"no\"", 2, 102, 202)
        assertTrue(gone(net(town(main, closed, south)).route(at(0.0, 0.2), spot(2.0, 2.2))!!))
        assertFalse(gone(net(town(main, closed, south), Travel.BIKE).route(at(0.0, 0.2), spot(2.0, 2.2))!!)); assertFalse(gone(net(town(main, closed, south), Travel.FOOT).route(at(0.0, 0.2), spot(2.0, 2.2))!!))
        fun rule(kind: String, to: Int, more: String = "") = """{"type":"relation","id":7,"members":[{"type":"way","ref":1,"role":"from"},{"type":"node","ref":2,"role":"via"},{"type":"way","ref":$to,"role":"to"}],"tags":{"type":"restriction","restriction":"$kind"$more}}"""
        extra += rule("no_left_turn", 2); assertTrue(gone(net(town(main, north, south)).route(at(0.0, 0.2), spot(2.0, 2.2))!!)); assertFalse(gone(net(town(main, north, south), Travel.FOOT).route(at(0.0, 0.2), spot(2.0, 2.2))!!))
        extra.clear(); extra += rule("only_straight_on", 1); assertTrue(gone(net(town(main, north, south)).route(at(0.0, 0.2), spot(2.0, 2.2))!!))
        extra.clear(); extra += rule("no_left_turn", 2, ",\"except\":\"motorcar\""); assertFalse(gone(net(town(main, north, south)).route(at(0.0, 0.2), spot(2.0, 2.2))!!)); extra.clear()
        fun w(vararg t: Pair<String, String>) = Streets.way(1, mapOf(*t), intArrayOf(0, 1))
        assertEquals(0, w("highway" to "residential", "motor_vehicle" to "no")!!.car); assertTrue(w("highway" to "residential", "motor_vehicle" to "no")!!.bike > 0)
        assertNull(w("highway" to "service", "access" to "private")); assertEquals(0, w("highway" to "motorway")!!.foot); assertEquals(1, w("highway" to "motorway")!!.ways(Travel.CAR))
        assertTrue(w("highway" to "path", "access" to "no", "foot" to "yes")!!.let { it.foot > 0 && it.bike == 0 }); assertEquals(27, w("highway" to "secondary", "maxspeed" to "30")!!.car)
        assertEquals(0, w("highway" to "footway")!!.bike); assertTrue(w("highway" to "footway", "bicycle" to "yes")!!.bike > 0)
        // unvollständige Antwort zählt nicht
        assertThrows(IOException::class.java) { Streets.parse(StringReader("""{"elements":[],"remark":"runtime error: Query timed out"}""")) }
    }
    @Test fun `Kreisel und Gabelung`() {
        // Ring 11-12-22-21 gegen den Uhrzeigersinn: 11 Süd, 12 Ost ... Zufahrt von 10 her, Ausfahrten bei 112 und 212
        val ring = way(1, "\"highway\":\"tertiary\",\"junction\":\"roundabout\"", 101, 102, 202, 201, 101)
        val s = town(ring, way(2, "\"highway\":\"tertiary\",\"name\":\"Zufahrt\"", 100, 101), way(3, "\"highway\":\"tertiary\",\"name\":\"Ost\"", 102, 103), way(4, "\"highway\":\"tertiary\",\"name\":\"Nord\"", 202, 302))
        assertEquals(listOf("roundabout:Im Kreisel 2. Ausfahrt, Nord", "arrive:Ziel: Ziel"), net(s).route(at(1.0, 0.1), spot(3.0, 2.0))!!.say())
        assertEquals("roundabout:Im Kreisel 1. Ausfahrt, Ost", net(s).route(at(1.0, 0.1), spot(1.0, 3.0))!!.say()[0])
        // eine Kurve ohne Abzweigung ist kein Hinweis
        assertEquals(1, net(town(way(1, "\"highway\":\"residential\"", 0, 1, 101, 201))).route(at(0.0, 0.1), spot(2.0, 1.0))!!.turns.size)
    }
    @Test fun `Antworten der Dienste`() {
        val p = Online.places("""{"features":[{"geometry":{"coordinates":[8.54,47.37]},"properties":{"name":"Zürich HB","street":"Bahnhofplatz","postcode":"8001","city":"Zürich","country":"Schweiz"}},
            {"geometry":{"coordinates":[8.5,47.3]},"properties":{"street":"Seeweg","housenumber":"5","postcode":"8002","city":"Zürich"}},{"geometry":{"coordinates":[8.5,47.3]},"properties":{}}]}""")
        assertEquals(listOf(Place("Zürich HB", "Bahnhofplatz, 8001 Zürich, Schweiz", 47.37, 8.54), Place("Seeweg 5", "8002 Zürich", 47.3, 8.5)), p)
        val r = Online.parse(osrm(), "Lea")
        assertEquals(listOf("left:Links abbiegen, Nordweg", "roundabout:Im Kreisel 2. Ausfahrt, A1", "keep_right:Rechts halten, Bern", "arrive:Ziel: Lea"), r.say())
        assertEquals(listOf(1, 2, 3, 4), r.turns.map { it.at }); assertEquals(5, r.lat.size); assertEquals(300.0, r.seconds, 0.0)
        assertThrows(Problem::class.java) { Online.parse("""{"code":"NoRoute"}""", "x") }
    }
    private fun osrm(): String {
        fun step(type: String, modifier: String, name: String, a: Pair<Double, Double>, b: Pair<Double, Double>, more: String = "") =
            """{"geometry":${JSONObject.quote(Geo.encode(listOf(a, b)))},"name":"$name","maneuver":{"type":"$type","modifier":"$modifier"$more}${if (name.isEmpty()) ",\"ref\":\"A1\"" else ""}}"""
        return """{"code":"Ok","routes":[{"duration":300,"legs":[{"steps":[${listOf(step("depart", "", "Hauptstrasse", at(0.0, 0.0), at(0.0, 9.0)), step("turn", "left", "Nordweg", at(0.0, 9.0), at(5.0, 9.0)),
            step("roundabout", "right", "", at(5.0, 9.0), at(9.0, 9.0), ",\"exit\":2"), step("fork", "slight right", "Bern", at(9.0, 9.0), at(9.0, 12.0)), step("arrive", "left", "Bern", at(9.0, 12.0), at(9.0, 12.0))).joinToString(",")}]}]}]}"""
    }
    @Test fun `Fahrt verfolgen`() {
        val g = Guide(Online.parse(osrm(), "Lea"), Travel.CAR)
        val first = g.step(); assertEquals("left", first.turn.action); assertEquals(888.0, first.toTurn, 15.0); assertEquals(0, first.say); assertEquals(300.0, first.seconds, 1.0)
        assertEquals(0, g.move(la(0.0), lo(3.0), 5.0).say); assertEquals(1, g.move(la(0.1), lo(6.0), 5.0).say); assertEquals(0, g.move(la(0.0), lo(6.5), 5.0).say); assertEquals(2, g.move(la(0.0), lo(8.5), 5.0).say)
        val next = g.move(la(0.4), lo(9.0), 5.0); assertEquals("roundabout", next.turn.action); assertFalse(next.lost)
        // daneben: erst nach drei Positionen
        assertEquals(listOf(false, false, true), (1..3).map { g.move(la(1.0), lo(11.0), 5.0).lost }); assertFalse(g.move(la(1.5), lo(9.0), 5.0).lost)
        g.move(la(8.9), lo(9.0), 5.0); val end = g.move(la(9.0), lo(11.9), 5.0); assertTrue(end.arrived)
    }
    @Test fun `Lange Route passt in eine Zeile`() {
        val n = 60_000; val r = java.util.Random(1)
        val route = Route(DoubleArray(n) { 47.0 + it * 0.00005 + r.nextDouble() * 0.0002 }, DoubleArray(n) { 8.0 + it * 0.00008 + Math.sin(it / 30.0) * 0.002 }, listOf(Turn(n - 1, "arrive", "")), 1.0)
        val t = System.nanoTime(); val line = Guide(route, Travel.CAR).line(); println("Linie ${(System.nanoTime() - t) / 1_000_000} ms, ${line.length} Zeichen")
        val whole = Protocol.line("route", "p" to line, "to" to "Ä".repeat(25)); assertTrue(whole.length <= Protocol.MAX_LINE + 20)
        val p = Geo.decode(line); assertEquals(route.lat.last(), p.last().first, 1e-5); assertEquals(route.lat[0], p[0].first, 1e-5)
    }

    // ---------- Steuerung ----------
    private class Fake : Navigator.Phone {
        var here: Pair<Double, Double>? = null; var follow: ((Double, Double, Double) -> Unit)? = null; var clock = 100_000L; var offline = false
        val said = mutableListOf<String>(); var found = emptyList<Place>(); var route: Route? = null; var routes = 0; val asked = mutableListOf<Cell>(); var cell: ((Cell) -> Streets)? = null
        override suspend fun here() = here ?: throw Problem("kein Standort")
        override fun near() = here
        override fun follow(use: ((Double, Double, Double) -> Unit)?) { follow = use }
        override fun say(text: String) { said += text }
        override fun search(text: String, near: Pair<Double, Double>?) = if (offline) throw IOException("weg") else found
        override fun route(from: Pair<Double, Double>, to: Place, by: Travel): Route { routes++; return if (offline) throw IOException("weg") else route!! }
        override fun cell(c: Cell): Streets { asked += c; return cell!!(c) }
        override fun now() = clock
    }
    private val sent = java.util.Collections.synchronizedList(mutableListOf<String>())
    private val phone = Fake()
    private val dir = File(app.cacheDir, "strassen${System.nanoTime()}")
    private val prefs = app.getSharedPreferences("nav${System.nanoTime()}", Context.MODE_PRIVATE)
    private fun make() = Navigator(prefs, MainScope(), StreetStore(dir), phone) { sent += it }
    private fun wait(what: String, done: () -> Boolean) { for (i in 0 until 500) { org.robolectric.shadows.ShadowLooper.idleMainLooper(); if (done()) return; Thread.sleep(10) }; fail("$what: $sent") }
    private fun fields(line: String) = JSONObject(line.removePrefix("GB(").trim().removeSuffix(")"))

    @Test fun `Von der Uhr aus ans Ziel`() {
        val n = make(); phone.here = at(0.0, 0.0); phone.route = Online.parse(osrm(), "Lea"); phone.found = listOf(Place("Lea|x", "Bern", la(9.0), lo(12.0)), Place("Café", "", 1.0, 1.0))
        n.fromWatch(JSONObject("""{"do":"find","q":"Lea"}""")); wait("Liste") { sent.size == 1 }
        val l = fields(sent[0]); assertEquals("list", l.getString("s")); assertEquals("Lea x|Bern\nCafé|", l.getString("list"))
        n.fromWatch(JSONObject("""{"do":"go","r":99,"i":0,"by":"car"}""")); assertTrue(sent.removeAt(1).contains("veraltet")); sent.clear()
        n.fromWatch(JSONObject("""{"do":"go","r":${l.getInt("r")},"i":0,"by":"bike"}""")); wait("Route") { sent.size == 3 }
        assertEquals(listOf("route", "nav", "dest"), sent.map { fields(it).getString("t") }); assertEquals(4, Geo.decode(fields(sent[0]).getString("p")).size)
        val nav = fields(sent[1]); assertEquals("left", nav.getString("action")); assertFalse(nav.getBoolean("buzz")); assertTrue(nav.getString("eta"), nav.getString("eta").matches(Regex("\\d\\d:\\d\\d, noch 2,\\d km")))
        assertTrue(n.running); assertEquals(Travel.BIKE, n.state.value.run!!.by); assertEquals("Lea|x", n.state.value.recent[0].name)
        // gleiche Lage: nichts Neues senden
        sent.clear(); phone.follow!!(la(0.0), lo(0.0), 5.0); assertEquals(0, sent.size)
        phone.follow!!(la(0.0), lo(8.0), 5.0); assertTrue(fields(sent.last()).getBoolean("buzz")); assertEquals("In 100 Metern: Links abbiegen, Nordweg", phone.said.last())
        // daneben: neue Route, aber höchstens alle 20 Sekunden
        repeat(6) { phone.follow!!(la(3.0), lo(3.0), 5.0) }; assertEquals(1, phone.routes); assertTrue(fields(sent.last()).getString("instr").startsWith("Neben der Route"))
        phone.clock += 21_000; sent.clear(); phone.follow!!(la(3.0), lo(3.0), 5.0); wait("neu") { phone.routes == 2 && sent.any { it.contains("\"route\"") } }
        // Uhr verbindet sich neu
        sent.clear(); n.report(); assertEquals(listOf("route", "nav"), sent.map { fields(it).getString("t") })
        phone.follow!!(la(9.0), lo(12.0), 5.0); assertEquals("Ziel erreicht", fields(sent.last()).getString("instr")); assertNull(phone.follow); assertEquals("Du hast dein Ziel erreicht.", phone.said.last())
        n.stop(); assertFalse(n.running); assertEquals("", fields(sent[sent.size - 2]).getString("p")); assertEquals(Navigation.NONE, sent.last())
    }
    @Test fun `Ohne Internet`() {
        val n = make(); phone.offline = true; phone.here = at(0.0, 0.2)
        n.search("Nordweg"); wait("Fehler") { n.state.value.error != null }; assertTrue(n.state.value.error!!.contains("gespeicherte Karte"))
        extra += """{"type":"node","id":5000,"lat":${la(1.0)},"lon":${lo(1.0)},"tags":{"place":"village","name":"Musterdorf"}}"""
        extra += """{"type":"node","id":5001,"lat":${la(2.0)},"lon":${lo(2.0)},"tags":{"shop":"bakery","name":"Bäckerei Müller"}}"""
        var fail = 1; val village = town(main, north, south)
        phone.cell = { if (fail-- > 0) throw Overpass.Busy(); if (it == Cell.at(47.02, 8.02)) village else Streets(LongArray(0), IntArray(0), IntArray(0), emptyList(), emptyList(), emptyList()) }
        n.load(null, 5); for (i in 0 until 400) { org.robolectric.shadows.ShadowLooper.idleMainLooper(1, java.util.concurrent.TimeUnit.SECONDS); if (n.state.value.loading == null) break; Thread.sleep(10) }
        assertEquals("Die Umgebung ist gespeichert.", n.state.value.regionNote); assertEquals(Cell.at(47.02, 8.02), phone.asked[0]); assertEquals(phone.asked.size - 1, n.state.value.cells); assertTrue(n.state.value.bytes > 100)
        fun find(q: String): List<Place> { n.search(q); wait(q) { n.state.value.busy == null }; assertNull(n.state.value.error); return n.state.value.found!! }
        assertEquals("Nordweg" to "Musterdorf", find("nordweg musterdorf")[0].let { it.name to it.detail }); assertEquals("Bäckerei Müller", find("backerei mull")[0].name); assertEquals("Musterdorf", find("Muster")[0].name)
        assertEquals(Place("47.1, 8.2", "Koordinaten", 47.1, 8.2), find("47.1, 8.2")[0]); assertEquals(0, find("gibtsnicht").size)
        n.go(find("Bäckerei")[0], Travel.CAR); wait("Route") { n.running }; assertEquals("Links abbiegen, Nordweg", n.state.value.run!!.text)
        // „Nur ohne Internet“ fragt den Dienst gar nicht
        n.stop(); val before = phone.routes; n.setOffline(true); n.go(spot(2.0, 2.0), Travel.FOOT); wait("zu Fuss") { n.running }; assertEquals(before, phone.routes); n.stop()
        n.go(Place("Fern", "", 48.5, 9.5), Travel.CAR); wait("zu fern") { n.state.value.error != null }; assertTrue(n.state.value.error!!.contains("ausserhalb"))
        n.clearRegion(); wait("leer") { n.state.value.cells == 0 }
    }
    @Test fun `Ziele merken`() {
        val n = make(); val a = Place("Zuhause", "Bern", 47.0, 7.0)
        n.star(a, true); n.star(a.copy(name = "Daheim"), true); assertEquals(listOf("Daheim"), make().state.value.saved.map { it.name })
        n.fromWatch(JSONObject("""{"do":"list"}""")); assertEquals("Daheim|Bern", fields(sent.last()).getString("list"))
        n.star(a, false); assertEquals(0, make().state.value.saved.size); assertEquals(emptyList<Place>(), Navigator.places("kaputt"))
    }
    @Test fun `Grosses Netz bleibt schnell`() {
        // 300 x 300 Kreuzungen
        val n = 300; val ids = LongArray(n * n) { it.toLong() }; val lat = IntArray(n * n) { 47_000_000 + it / n * 900 }; val lon = IntArray(n * n) { 8_000_000 + it % n * 1300 }
        val ways = (0 until n).flatMap { k -> listOf(Streets.Way(k.toLong(), "W$k", 50, 15, 5, 15, 7, IntArray(n) { k * n + it }), Streets.Way(1000L + k, "S$k", 30, 15, 5, 15, 7, IntArray(n) { it * n + k })) }
        val s = Streets(ids, lat, lon, ways, emptyList(), emptyList())
        val t = System.nanoTime(); val r = Network(listOf(s), Travel.CAR).route(47.0001 to 8.0001, Place("x", "", 47.2685, 8.388))!!; val ms = (System.nanoTime() - t) / 1_000_000
        println("Netz $ms ms, ${r.turns.size} Hinweise"); assertTrue(r.turns.size <= 4); assertTrue("$ms ms", ms < 8000)
    }
}
