package io.github.blackberry5155.smartwatch

import android.app.*
import android.content.Intent
import android.graphics.Bitmap
import android.location.Location
import android.os.Process
import android.service.notification.StatusBarNotification
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.*
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.io.File
import java.time.LocalDate
import java.time.format.DateTimeFormatter

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "de-w412dp-h915dp-420dpi")
class AndroidTest {
    @get:Rule val compose = createAndroidComposeRule<androidx.activity.ComponentActivity>()
    private val app: App = ApplicationProvider.getApplicationContext()
    private val sent = mutableListOf<String>()
    private val now = System.currentTimeMillis() + 5000
    private lateinit var messages: Messages
    private val shipped = mutableListOf<Pair<Long, ByteArray>>()
    private var broken = false
    private val photos = Photos(app, kotlinx.coroutines.MainScope(), { sent += it }) { id, jpeg -> if (broken) error("weg"); shipped += id to jpeg }
    private fun wait(done: () -> Boolean) { for (i in 0 until 300) { org.robolectric.shadows.ShadowLooper.idleMainLooper(); if (done()) return; Thread.sleep(10) }; fail("kam nicht: $sent ${Log.text().takeLast(300)}") }
    private fun image(w: Int, h: Int): android.net.Uri {
        val b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888).apply { eraseColor(0xFF2060C0.toInt()) }
        return android.net.Uri.fromFile(java.io.File.createTempFile("foto", ".jpg", app.cacheDir).apply { outputStream().use { b.compress(Bitmap.CompressFormat.JPEG, 90, it) } })
    }
    private fun chatWith(vararg m: Pair<Long, android.net.Uri?>, type: String = "image/jpeg", text: String = "📷 Foto"): Notification {
        val style = Notification.MessagingStyle(Person.Builder().setName("Ich").build())
        m.forEach { (at, uri) -> style.addMessage(Notification.MessagingStyle.Message(text, now + at, Person.Builder().setName("Lea").build()).apply { if (uri != null) setData(type, uri) }) }
        return Notification.Builder(app, "c").setSmallIcon(R.drawable.ic_watch).setStyle(style).build()
    }
    private fun field(line: String, key: String) = Regex("\"$key\":(\\d+)").find(line)!!.groupValues[1].toLong()

    @Test fun `Foto aus einer Nachricht`() {
        val signal = "org.thoughtcrime.securesms"
        post(signal, chatWith(0L to null)); assertEquals(1, sent.size)              // noch nicht geladen
        val first = image(1200, 900); post(signal, chatWith(0L to first))
        wait { messages.flush(); sent.size == 2 }
        assertTrue(sent[0], sent[0].contains("\"body\":\"Foto\"")); assertTrue(sent[1], sent[1].startsWith("GB({\"t\":\"photo\""))
        assertEquals(now / 1000, field(sent[0], "when")); assertEquals(field(sent[0], "at"), field(sent[1], "at")); assertEquals(field(sent[0], "id"), field(sent[1], "id"))
        // zwei auf einmal gehören zu derselben Zeile; das alte kommt nicht noch einmal
        post(signal, chatWith(0L to first, 10L to image(300, 200), 20L to image(100, 4000)))
        wait { messages.flush(); sent.size == 5 }
        val at = field(sent[2], "at"); assertEquals(listOf(at, at), sent.drop(3).map { field(it, "at") }); assertEquals(2, sent.drop(3).map { field(it, "p") }.toSet().size)
        for ((line, size) in listOf(sent[1] to (362 to 271))) {
            photos.show(field(line, "p")); wait { shipped.size == 1 }
            val b = android.graphics.BitmapFactory.decodeByteArray(shipped[0].second, 0, shipped[0].second.size)
            assertEquals(size, b.width to b.height); assertTrue(shipped[0].second.size < 60_000)
            assertTrue(android.graphics.Color.blue(b.getPixel(100, 100)) > 150)
        }
        // vergrössert: so scharf wie möglich
        photos.show(field(sent[1], "p"), true); wait { shipped.size == 2 }
        val big = android.graphics.BitmapFactory.decodeByteArray(shipped[1].second, 0, shipped[1].second.size)
        assertEquals(1154 to 866, big.width to big.height)
        val noise = Bitmap.createBitmap(2000, 2000, Bitmap.Config.ARGB_8888); val r = java.util.Random(1)
        noise.setPixels(IntArray(4_000_000) { r.nextInt() or (0xFF shl 24) }, 0, 2000, 0, 0, 2000, 2000)
        assertTrue(Photos.large(noise).size < 400_000)
        broken = true; photos.show(field(sent[1], "p")); wait { sent.size == 6 }; assertTrue(sent[5], sent[5].contains("kam nicht an"))
        photos.show(99); assertTrue(sent[6], sent[6].contains("\"p\":99,\"msg\":\"Das Foto ist nicht mehr da"))
        // kein Bild, und eines, das sich nicht lesen lässt
        post(signal, chatWith(30L to image(50, 50), type = "video/mp4")); post(signal, chatWith(40L to android.net.Uri.parse("content://weg/1"), text = ""))
        repeat(30) { org.robolectric.shadows.ShadowLooper.idleMainLooper(); Thread.sleep(10) }; messages.flush()
        assertEquals(9, sent.size); assertTrue(sent[8], sent[8].contains("\"body\":\"Foto\""))
    }
    @Test fun `Foto aus anderen Apps`() {
        val b = Bitmap.createBitmap(800, 800, Bitmap.Config.ARGB_8888)
        post("com.klingel", Notification.Builder(app, "c").setSmallIcon(R.drawable.ic_watch).setContentTitle("Tür").setContentText("Jemand ist da").setStyle(Notification.BigPictureStyle().bigPicture(b)).build())
        wait { messages.flush(); sent.size == 2 }
        assertEquals(field(sent[0], "id"), field(sent[1], "id")); photos.show(field(sent[1], "p")); wait { shipped.size == 1 }
    }
    @Test fun `Solange die Uhr schläft, bleiben mehrere Nachrichten eines Chats`() {
        val wa = "com.whatsapp"
        fun quiet(n: Notification) = messages.posted(StatusBarNotification(wa, wa, 1, "x", 10001, 1, 0, n, Process.myUserHandle(), System.currentTimeMillis() + 60_000), null)
        for (i in 1..9) quiet(chat(null, Triple("Anna", "Nr $i", i * 10L)))
        messages.flush(); assertEquals((4..9).map { "Nr $it" }, sent.map { Regex("Nr \\d").find(it)!!.value })
    }
    @Test fun `Grösse der Fotos`() {
        assertEquals(362 to 271, Photos.fit(4000, 3000)); assertEquals(300 to 400, Photos.fit(3000, 4000)); assertEquals(200 to 100, Photos.fit(200, 100)); assertEquals(8 to 400, Photos.fit(10, 9000))
        assertEquals(1000 to 1000, Photos.fitLarge(3000, 3000)); assertEquals(640 to 480, Photos.fitLarge(640, 480)); assertEquals(8000 to 8, Photos.fitLarge(20000, 10))
    }

    @Before fun fresh() {
        WatchApp.fromWatch = null
        app.getSharedPreferences("t", 0).edit().clear().commit()
        messages = Messages(app, app.getSharedPreferences("t", 0), photos) { sent += it }
    }
    private fun post(pkg: String, n: Notification, id: Int = 1): StatusBarNotification {
        val s = StatusBarNotification(pkg, pkg, id, "x", 10001, 1, 0, n, Process.myUserHandle(), System.currentTimeMillis() + 60_000)
        messages.posted(s, null); messages.flush()
        return s
    }
    private fun chat(title: String?, vararg m: Triple<String?, String, Long>, reply: Boolean = true): Notification {
        val style = Notification.MessagingStyle(Person.Builder().setName("Ich").build()).setConversationTitle(title).setGroupConversation(title != null)

        m.forEach { (who, text, at) -> style.addMessage(text, now + at, who?.let { Person.Builder().setName(it).build() }) }
        val b = Notification.Builder(app, "c").setSmallIcon(R.drawable.ic_watch).setStyle(style)
        if (reply) b.addAction(Notification.Action.Builder(null, "Antworten", PendingIntent.getBroadcast(app, 1, Intent("antwort"), PendingIntent.FLAG_MUTABLE))
            .addRemoteInput(RemoteInput.Builder("k").build()).build())
        return b.build()
    }

    @Test fun `Chats kommen einmal und ohne eigene Nachrichten`() {
        val wa = "com.whatsapp"
        post(wa, chat(null, Triple("Anna 🌸", "Hoi", 0)))
        assertTrue(sent.single(), sent[0].contains("\"src\":\"WhatsApp\",\"title\":\"Anna\",\"body\":\"Hoi\",\"reply\":true"))
        post(wa, chat(null, Triple("Anna 🌸", "Hoi", 0)))
        assertEquals("nur aktualisiert", 1, sent.size)
        post(wa, chat(null, Triple("Anna 🌸", "Hoi", 0), Triple(null, "Selber", 10)))
        assertEquals("eigene", 1, sent.size)
        post(wa, chat(null, Triple("Anna 🌸", "Hoi", 0), Triple(null, "Selber", 10), Triple("Anna 🌸", "Wie gohts?", 20)))
        assertTrue(sent[1], sent[1].contains("\"body\":\"Wie gohts?\""))
        val group = post(wa, chat("Familie (2 Nachrichten)", Triple("Papa", "Essen!", 30), Triple("Lea", "🎉", 40)), 2)
        assertTrue(sent[2], sent[2].contains("\"title\":\"Familie\",\"body\":\"Papa: Essen!\\nLea: (Emoji, Bild oder Sprachnachricht)\""))
        messages.removed(group)
        assertTrue(sent[3], sent[3].contains("\"t\":\"notify-\""))
    }
    @Test fun `Antworten gehen an den richtigen Chat`() {
        post("com.whatsapp", chat(null, Triple("Anna", "Hoi", 0)))
        assertFalse(messages.reply(ChatApp.SIGNAL, "Anna", "x")); assertFalse(messages.reply(ChatApp.WHATSAPP, "Ann", "x"))
        assertTrue(messages.reply(ChatApp.WHATSAPP, "Anna", "Bis später"))
        org.robolectric.shadows.ShadowLooper.idleMainLooper()
        val i = shadowOf(app).broadcastIntents.last { it.action == "antwort" }
        assertEquals("Bis später", RemoteInput.getResultsFromIntent(i).getCharSequence("k").toString())
    }
    @Test fun `Andere Mitteilungen`() {
        fun plain(text: String) = Notification.Builder(app, "c").setSmallIcon(R.drawable.ic_watch).setContentTitle("Paket").setContentText(text).build()
        post("com.post.app", plain("Unterwegs")); post("com.post.app", plain("Unterwegs"))
        assertEquals(1, sent.size); assertTrue(sent[0], sent[0].contains("\"reply\":false"))
        assertEquals(setOf("com.post.app"), messages.knownApps)
        messages.enable("com.post.app", false); post("com.post.app", plain("Zugestellt")); assertEquals(1, sent.size)
        post("com.musik", plain("x").also { it.flags = it.flags or Notification.FLAG_ONGOING_EVENT }); assertEquals(1, sent.size)
    }
    @Test fun `Navigation mit Pfeil`() {
        val b = Bitmap.createBitmap(64, 64, Bitmap.Config.ARGB_8888)
        for (y in 0 until 64) for (x in 0 until 8) b.setPixel(x, y, -1)
        val n = Notification.Builder(app, "c").setSmallIcon(R.drawable.ic_watch).setLargeIcon(b).setOngoing(true).setCategory(Notification.CATEGORY_NAVIGATION)
            .setContentTitle("200 m · Links abbiegen").setSubText("Ankunft 14:32").build()
        val line = Navigation.line(app, n)
        assertTrue(line, line.contains("\"distance\":\"200 m\"") && line.contains("\"eta\":\"14:32\""))
        val icon = android.util.Base64.decode(Regex("\"icon\":\"([^\"]+)").find(line)!!.groupValues[1], 0)
        assertEquals(512, icon.size)
        for (i in icon.indices) assertEquals(if (i % 8 == 0) -1 else 0, icon[i].toInt())
    }
    @Test fun `GPS, Wetter und Versionen von GitHub`() {
        assertEquals("GB({\"t\":\"gps\",\"lat\":47.123457,\"lon\":8.500000,\"speed\":36.0})\n", Gps.line(Location("x").apply { latitude = 47.1234567; longitude = 8.5; speed = 10f }))
        assertEquals("GB({\"t\":\"weather\",\"temp\":275.65,\"txt\":\"Regen\"})\n", Weather.line("""{"current":{"temperature_2m":2.5,"weather_code":61}}"""))
        val r = Firmware.parse("""[{"tag_name":"v2.9.0","body":"b","published_at":"2027-01-02T00:00:00Z","assets":[{"name":"x.bin","browser_download_url":"u","size":5,"digest":"sha256:ab"}]},
            {"tag_name":"v3.0.0","draft":true,"assets":[]},{"tag_name":"v2.5.0","assets":[]},{"tag_name":"v2.10.0","assets":[{"name":"x.bin","browser_download_url":"u","size":5,"digest":null}]}]""")
        assertEquals(listOf("2.10.0", "2.9.0"), r.map { it.version }); assertEquals("ab", r[1].sha256); assertNull(r[0].sha256)
        val both = """[{"tag_name":"app-1.10.0","assets":[{"name":"SmartWatch-App-1.10.0.apk","browser_download_url":"a","size":7,"digest":null}]},
            {"tag_name":"v2.1.0","assets":[{"name":"x.bin","browser_download_url":"u","size":5,"digest":null}]},{"tag_name":"app-1.9.0","assets":[{"name":"y.apk","browser_download_url":"b","size":7,"digest":null}]}]"""
        assertEquals(listOf("2.1.0"), Firmware.parse(both).map { it.version })
        assertEquals(listOf("1.10.0", "1.9.0"), Firmware.parse(both, "app-", ".apk").map { it.version })
    }
    @Test fun `Antwort von Android auf das App-Update`() {
        fun answer(status: Int, id: Int = 0) = AppUpdate.Result().onReceive(app, Intent().putExtra("android.content.pm.extra.STATUS", status)
            .putExtra("android.content.pm.extra.SESSION_ID", id).putExtra(Intent.EXTRA_INTENT, Intent("frage")))
        AppUpdate.state.value = Firmware.State.Idle
        answer(3, 99); assertEquals("fremde Sitzung", Firmware.State.Idle, AppUpdate.state.value)
        answer(-1); assertEquals("frage", shadowOf(app as android.app.Application).nextStartedActivity.action)
        answer(3); assertTrue((AppUpdate.state.value as Firmware.State.Done).text.contains("nicht bestätigt"))
        answer(0); assertTrue((AppUpdate.state.value as Firmware.State.Done).ok)
        AppUpdate.state.value = Firmware.State.Idle
    }
    @Test fun `Postausgang wartet, wenn das Handy gesperrt ist`() {
        val prefs = app.getSharedPreferences("t", 0)
        shadowOf(app.getSystemService(KeyguardManager::class.java)).setKeyguardLocked(true)
        var online = true; val told = mutableListOf<String>()
        val box = Outbox(app, prefs, messages, Hub.contacts) { online && told.add(it) }
        fun idle() = org.robolectric.shadows.ShadowLooper.idleMainLooper()
        post("org.thoughtcrime.securesms", chat(null, Triple("Lea", "Hoi", 0)))
        box.add(5, "signal", "Lea", "Ja"); idle()
        assertTrue(told.last(), told.last().contains("\"id\":5,\"msg\":\"gesendet\""))
        online = false
        box.add(6, "signal", "Fremd", "x"); box.add(6, "signal", "Fremd", "x"); idle()
        assertEquals(2, box.items.value.size); assertEquals(Outbox.Status.FAILED, box.items.value[0].status)
        val again = Outbox(app, prefs, messages, Hub.contacts) { told.add(it) }
        again.report(); assertTrue(told.last(), told.last().contains("\"id\":6,\"msg\":\"nicht gesendet"))
    }

    @Test fun `Nur eine Uhr mit dem richtigen Geheimnis gilt`() {
        val prefs = app.getSharedPreferences("t", 0); val keys = WatchKeys(prefs); val a = "3C:DC:75:AA:01:FE"
        assertEquals(WatchKeys.Next.LEGACY, keys.next(a, false)); assertEquals(WatchKeys.Next.PAIR, keys.next(a, true))
        val secret = ByteArray(16) { (it * 17).toByte() }; val nonce = ByteArray(16) { (200 + it).toByte() }
        keys[a] = secret
        assertArrayEquals(secret, WatchKeys(prefs)[a])
        assertEquals(WatchKeys.Next.CHECK, keys.next(a, true)); assertEquals("kein Rückschritt", WatchKeys.Next.REFUSE, keys.next(a, false))
        assertEquals("andere Uhr", WatchKeys.Next.PAIR, keys.next("00:11:22:33:44:55", true))
        val good = WatchKeys.answer(secret, nonce)
        assertEquals("wie auf der Uhr", "1da48c58515d599f1968f15c2e10c3b3", good.joinToString("") { "%02x".format(it) })
        assertTrue(WatchKeys.genuine(secret, nonce, good))
        assertFalse(WatchKeys.genuine(secret, nonce, null)); assertFalse(WatchKeys.genuine(secret, nonce, ByteArray(0)))
        assertFalse(WatchKeys.genuine(secret, nonce, good.copyOf(8))); assertFalse(WatchKeys.genuine(secret, ByteArray(16), good))
        keys[a] = null; assertNull(keys[a]); assertEquals(WatchKeys.Next.LEGACY, keys.next(a, false))
        prefs.edit().putString("key $a", "zz").commit(); assertNull(keys[a])
    }
    @Test fun `Downloads nur aus dem eigenen Repository und mit Pruefsumme`() {
        val ok = "https://github.com/Blackberry5155/ESP-C3-Watch/releases/download/v2.2.0/x.bin"; val sum = "a".repeat(64)
        fun r(url: String, sha: String?) = Firmware.Release("2.2.0", "", "", url, 5, sha)
        Firmware.checkSource(r(ok, sum))
        for (bad in listOf(r(ok, null), r(ok, "ab"), r("http" + ok.drop(5), sum), r("https://github.com/Fremd/ESP-C3-Watch/releases/download/x.bin", sum), r("https://github.com.example.org/x.bin", sum)))
            assertThrows(Problem::class.java) { Firmware.checkSource(bad) }
    }

    // ---------- Bilder der Seiten ----------
    @Test fun `Anruf weckt die Uhr und wird nach dem Verbinden gemeldet`() {
        assertEquals("7a1e0005-5b0e-4c2a-9c3f-3cdc75aa01fe", Beacon.id("3C:DC:75:AA:01:FE").toString())
        val rings = mutableListOf<Boolean>()
        val calls = Calls(app, { sent += it }) { rings += it }
        fun phone(state: String, number: String? = null) = calls.onReceive(app, Intent().putExtra("state", state).putExtra("incoming_number", number))
        calls.report()
        assertTrue(sent.single().contains("\"cmd\":\"end\""))
        phone("RINGING"); phone("RINGING", "0791234567"); sent.clear()
        calls.report()
        assertTrue(sent.single(), sent[0].contains("\"cmd\":\"incoming\",\"name\":\"0791234567\""))
        phone("OFFHOOK"); sent.clear(); calls.report()
        assertTrue("im Gespräch nichts melden", sent.isEmpty())
        phone("IDLE")
        assertEquals(listOf(true, true, false, false), rings)
    }
    /** Kommt eine Seite nicht zur Ruhe, soll das schnell auffallen. */
    @org.junit.Before fun patience() { Class.forName("androidx.test.espresso.IdlingPolicies").getMethod("setMasterPolicyTimeout", Long::class.java, java.util.concurrent.TimeUnit::class.java).invoke(null, 15L, java.util.concurrent.TimeUnit.SECONDS) }
    private var dialog = false
    private var lockPage: () -> LockPage = { LockPage() }
    private var backupPage: () -> BackupPage = { BackupPage() }
    private var nav = NavPage()
    private val goals = listOf(Place("Zürich HB", "Bahnhofplatz, 8001 Zürich, Schweiz", 47.37, 8.54), Place("Anna", "Seeweg 5, 3000 Bern", 46.9, 7.4))
    @Test fun navi() { nav = NavPage(Navigator.State(shown = true, saved = goals, recent = goals.take(1), cells = 25, bytes = 9_400_000)); page("navi", 0, true, connected, true) }
    @Test fun naviTreffer() { nav = NavPage(Navigator.State(shown = true, found = goals, saved = goals.take(1))); page("navi-treffer", 0, false, connected, true) { compose.onNodeWithText("Gespeichert").assertExists() } }
    @Test fun naviZiel() { nav = NavPage(Navigator.State(shown = true, chosen = goals[0], error = "Das Handy findet seinen Standort nicht.")); page("navi-ziel", 0, true, connected, true) }
    @Test fun naviFahrt() { nav = NavPage(Navigator.State(shown = true, run = Navigator.Run(goals[0], Travel.BIKE, "250 m", "Links abbiegen, Bahnhofstrasse", "left", "14:32, noch 2,4 km"), loading = Navigator.Loading(3, 25, "Feld 4 von 25")), asleep = true); page("navi-fahrt", 0, true, connected, true, scale = 1.5f) }
    private fun page(name: String, tab: Int, dark: Boolean, watch: WatchState, ok: Boolean, state: Firmware.State = Firmware.State.Idle, phone: Firmware.State = Firmware.State.Idle,
                     files: FilesPage = FilesPage(), look: Customizer.State = Customizer.State(Look()), scale: Float = 1f, photo: Bitmap? = null, start: String = Firmware.MAIN, change: ((Look) -> Look) -> Unit = {}, then: () -> Unit = {}) {
        fun s(t: String, d: Boolean, x: Boolean = false) = Step(t, "Bringt Nachrichten, Navigation und Musik auf die Uhr.", d, x) {}
        val steps = listOf(s("Bluetooth", true), s("Zugriff auf Mitteilungen", ok, true), s("Bedienungshilfe", ok, true), s("Kontakte", true))
        val box = if (!ok) emptyList() else listOf(Outbox.Item(1, ChatApp.WHATSAPP, "Anna Müller", "Ich bin in zehn Minuten da, fangt schon mal an", 0, Outbox.Status.WAITING, "wartet: Handy entsperren"),
            Outbox.Item(2, ChatApp.SIGNAL, "Lea", "Super, danke!", 0, Outbox.Status.SENT, "gesendet"))
        val releases = Result.success(listOf(Firmware.Release("2.1.0", "2027-01-10", "Neue Zifferblätter", "u", 1, null), Firmware.Release("2.0.0", "2026-12-27", "", "u", 1, null)))
        val branches = listOf(Firmware.Release("2.4.1", "2027-01-12", "abc1234: Tiefschlaf", "u", 1, null, "claude/sprache-gemini-boot"))
        compose.setContent {
            val branch = remember { mutableStateOf(start) }
            val density = androidx.compose.ui.platform.LocalDensity.current
            androidx.compose.runtime.CompositionLocalProvider(androidx.compose.ui.platform.LocalDensity provides androidx.compose.ui.unit.Density(density.density, scale)) { SmartWatchTheme(dark) {
                Main(WatchPage(watch, steps, if (ok) null else listOf(Found("a", "Bangle.js a1b2", -50)), box, !ok, {}, {}, {}, {}, {}, {}, lockPage(), files = files, nav = nav),
                    LookPage(watch, live?.let { Customizer.State(it.value, !watch.awake) } ?: look, emptyList(), { Pictures(app).bitmap(it) }, change, {}, {}, photo, {}, {}),
                    UpdatePage(watch, state, releases, branches, branch.value, { branch.value = it }, {}, {}, {}, {}, {}, AppPage("1.2.0", phone, listOf(Firmware.Release("1.3.0", "2027-01-11", "", "u", 1, null)), {}, {}, {})),
                    SettingsPage(watch, steps, listOf(AppSwitch("a", "Signal", true), AppSwitch("b", "Post", false)), { _, _ -> }, true, {}, speechCard, {}, {}, {}, backupPage()), tab)
            } }
        }
        if (state is Firmware.State.Busy || phone is Firmware.State.Busy) compose.mainClock.autoAdvance = false
        then()
        val dir = File(System.getProperty("java.io.tmpdir"), "smartwatch-bilder").apply { mkdirs() }
        File(dir, "$name.png").outputStream().use { 
            val view = (if (photo != null || dialog) org.robolectric.shadows.ShadowDialog.getLatestDialog().window else compose.activity.window)!!.decorView
            compose.runOnUiThread { Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also { b -> view.draw(android.graphics.Canvas(b)) } }
                .compress(Bitmap.CompressFormat.PNG, 90, it)
        }
    }
    private val connected get() = WatchState("a", true, 87, "2.0.0", (0L..6L).associate { LocalDate.now().minusDays(it).format(DateTimeFormatter.BASIC_ISO_DATE) to (4200 + it.toInt() * 1337 % 7000) })
    private var speechCard = SpeechCard()
    @Test fun sprachpaket() {
        var tries = 0; var opened = 0
        speechCard = SpeechCard(Firmware.State.Done(false, "Das Handy lädt das Sprachpaket nicht über diese App."), { tries++ }, {}, { opened++ })
        page("sprache", 4, true, connected, true) {
            compose.onNodeWithText("Noch einmal versuchen").performScrollTo().performClick(); compose.onNodeWithText("Spracheinstellungen öffnen").performScrollTo().performClick()
        }
        assertEquals(1, tries); assertEquals(1, opened)
    }
    @Test fun uhr() { page("uhr", 0, true, connected, true); compose.onNodeWithText("Uhr suchen").assertIsDisplayed() }
    @Test fun dateien() {
        val new = connected.copy(firmware = "2.8.0")
        val list = listOf(WatchFile("/Musik", true), WatchFile("/Ferien am Meer.jpg", false, 3_456_789, 0x5C9C0000), WatchFile("/Lied.mp3", false, 4_200_000), WatchFile("/notiz.txt", false, 812))
        val state = WatchFiles.State(true, "/", list, work = WatchFiles.Work("Wird geladen", "Lied.mp3", 0.42f))
        page("dateien", 0, true, new, true, files = FilesPage(state, Player.State("Sommer", true)))
        compose.onNodeWithText("Musik").assertIsDisplayed(); compose.onNodeWithText("3,4 MB, 28.04.2026").assertIsDisplayed(); compose.onNodeWithText("Wird geladen, 42 %").assertIsDisplayed()
        compose.onNodeWithText("Datei vom Handy hierher laden").assertIsNotEnabled()
    }
    /** Hält die Uhr der Animationen an und schaut mitten in die Wechsel. */
    @Test fun uebergaenge() {
        val files = mutableStateOf(WatchFiles.State()); val now = mutableStateOf(connected.copy(firmware = "2.8.0"))
        compose.setContent { SmartWatchTheme(true) {
            Main(WatchPage(now.value, emptyList(), null, emptyList(), false, {}, {}, {}, {}, {}, {}, files = FilesPage(files.value)),
                LookPage(now.value, Customizer.State(Look()), emptyList(), { null }, {}, {}, {}, null, {}, {}),
                UpdatePage(now.value, Firmware.State.Idle, null, emptyList(), Firmware.MAIN, {}, {}, {}, {}, {}, {}, AppPage("1", Firmware.State.Idle, null, {}, {}, {})),
                SettingsPage(now.value, emptyList(), emptyList(), { _, _ -> }, true, {}, SpeechCard(), {}, {}, {}))
        } }
        compose.waitForIdle(); compose.mainClock.autoAdvance = false
        fun go(ms: Int) = repeat(ms / 16) { androidx.compose.runtime.snapshots.Snapshot.sendApplyNotifications(); compose.waitForIdle(); compose.mainClock.advanceTimeByFrame() }
        fun part(name: String) { go(160); shoot("weg-$name") }
        fun end() = go(1500)
        val list = listOf(WatchFile("/Musik", true), WatchFile("/notiz.txt", false, 812))
        files.value = WatchFiles.State(true, "/", list); part("dateien"); end()
        compose.onNodeWithText("notiz.txt").assertIsDisplayed(); compose.onNodeWithText("Verbunden").assertDoesNotExist()
        files.value = WatchFiles.State(true, "/Musik", listOf(WatchFile("/Musik/a.mp3", false, 5))); part("ordner"); end()
        compose.onNodeWithText("a.mp3").assertIsDisplayed(); compose.onNodeWithText("notiz.txt").assertDoesNotExist()
        // Beim Schliessen steht noch der letzte Inhalt da, und Zurück gehört schon nicht mehr dieser Seite
        files.value = WatchFiles.State(); go(80); compose.onNodeWithText("a.mp3").assertExists()
        compose.runOnUiThread { assertFalse(compose.activity.onBackPressedDispatcher.hasEnabledCallbacks()) }
        end(); compose.onNodeWithText("a.mp3").assertDoesNotExist(); compose.onNodeWithText("Verbunden").assertIsDisplayed()
        now.value = now.value.copy(connected = false, asleep = true); part("schlaf"); end()
        compose.onNodeWithText("Uhr schläft").assertIsDisplayed(); compose.onNodeWithText("Verbunden").assertDoesNotExist()
        compose.onNodeWithText("Apps").performClick(); part("apps"); compose.onNodeWithText("Einstellungen").performClick(); go(48); compose.onNodeWithText("Uhr").performClick(); end()
        compose.onNodeWithText("Uhr schläft").assertIsDisplayed(); compose.onNodeWithText("Hilfe").assertDoesNotExist(); compose.onNodeWithText("Auf der Uhr").assertDoesNotExist()
        compose.mainClock.autoAdvance = true
    }
    private fun shoot(name: String) = File(File(System.getProperty("java.io.tmpdir"), "smartwatch-bilder").apply { mkdirs() }, "$name.png").outputStream().use {
        val view = compose.activity.window.decorView
        compose.runOnUiThread { Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also { b -> view.draw(android.graphics.Canvas(b)) } }.compress(Bitmap.CompressFormat.PNG, 90, it)
    }
    @Test fun dateiBild() {
        val f = WatchFile("/bilder/d0000001.565", false, 411640)
        page("datei", 0, false, connected.copy(firmware = "2.8.0"), true, files = FilesPage(WatchFiles.State(true, "/bilder", listOf(f), file = f, look = WatchFiles.Look.Picture(Pictures(app).bitmap("d0000001")!!))))
        compose.onNodeWithContentDescription("Bild d0000001.565").assertIsDisplayed()
        compose.onNode(androidx.compose.ui.test.hasScrollToIndexAction()).performScrollToNode(hasText("Löschen")); compose.onNodeWithText("Löschen").performClick(); compose.onNodeWithText("Datei löschen?").assertExists()
    }
    @Test fun dateienFehler() { page("dateienFehler", 0, true, connected.copy(firmware = "2.8.0"), true, files = FilesPage(WatchFiles.State(true, "/x", error = "Den Ordner gibt es nicht."))); compose.onNodeWithText("Nochmal versuchen").assertIsEnabled() }
    @Test fun dateienAlt() { page("dateienAlt", 0, true, connected.copy(firmware = "2.7.5"), true); compose.onNodeWithText("SD-Karte öffnen").assertDoesNotExist(); compose.onNodeWithText("Die SD-Karte ansehen geht ab Firmware 2.8.0.").assertExists() }
    @Test fun schlaf() { page("schlaf", 0, true, connected.copy(connected = false, asleep = true), true); compose.onNodeWithText("Uhr schläft").assertIsDisplayed(); compose.onNodeWithText("Uhr suchen").assertDoesNotExist() }
    @Test fun koppeln() { page("koppeln", 0, true, connected.copy(connected = false, trust = Trust.PAIR), true); compose.onNodeWithText("Koppeln").assertIsEnabled() }
    @Test fun fremd() { page("fremd", 0, false, connected.copy(connected = false, trust = Trust.LOST), true); compose.onNodeWithText("Neu koppeln").assertIsEnabled() }
    @Test fun code() { page("code", 0, true, connected.copy(connected = false, trust = Trust.CODE), true, Firmware.State.Busy("", null)) }
    @Test fun suche() { page("suche", 0, true, WatchState(), false) }
    @Test fun update() { page("update", 3, true, connected, true); compose.onNodeWithText("Version 2.1.0 installieren").assertIsEnabled(); compose.onNodeWithText("Anzeigen").performClick(); compose.onNodeWithText("2027-01-10").assertExists() }
    @Test fun branchWaehlen() = page("branch", 3, true, connected.copy(firmware = "2.4.1"), true) {
        compose.onNodeWithText("Die Uhr ist aktuell.").assertExists()
        compose.onNodeWithText("Ändern").performClick(); compose.onNodeWithText("claude/sprache-gemini-boot").performClick()
        compose.onNodeWithText("Branch wählen").assertDoesNotExist(); compose.onNodeWithText("Version 2.4.1 vom 2027-01-12").assertExists()
        compose.onNodeWithText("Version 2.4.1 installieren").assertIsEnabled()
    }
    @Test fun branchWeg() = page("branch-weg", 3, false, connected, true, start = "alt") { compose.onNodeWithText("Von diesem Branch gibt es keine fertige Firmware. Wähle einen anderen.").assertExists() }
    @Test fun `Branches aus den Releases lesen`() {
        fun r(tag: String, file: String, draft: Boolean = false) = """{"tag_name":"$tag","draft":$draft,"published_at":"2027-01-12T10:00:00Z","body":"x","assets":[{"name":"$file","size":5,"browser_download_url":"https://github.com/${Firmware.REPO}/releases/download/$tag/$file","digest":"sha256:${"a".repeat(64)}"}]}"""
        val json = "[" + listOf(r("branch/z-17668700001234567", "SmartWatch-2.5.0.bin"), r("branch/claude/v9", "SmartWatch-2.4.1.bin"), r("branch/x", "x.bin", true), r("v2.4.0", "SmartWatch-2.4.0.bin"), r("app-1.6.0", "a.apk"))
            .joinToString() + ",{\"tag_name\":\"branch/leer\",\"assets\":[]}]"
        val all = Firmware.branches(json)
        assertEquals(listOf("claude/v9" to "2.4.1", "z-17668700001234567" to "2.5.0"), all.map { it.branch to it.version }); all.forEach(Firmware::checkSource)
        assertEquals(listOf("2.4.0"), Firmware.parse(json).map { it.version })
    }
    @Test fun appLaden() { page("app-laden", 3, true, connected, true, phone = Firmware.State.Busy("Die App wird geladen", 0.42f)) }
    @Test fun laden() { page("laden", 3, false, connected, true, Firmware.State.Busy("Wird auf die Uhr übertragen", 0.42f)) }
    @Test fun einstellungen() { page("einstellungen", 4, false, connected, false) }

    // ---------- Anpassen ----------
    private val fresh get() = connected.copy(firmware = "2.3.0")
    @Test fun karteEinstellen() {
        var look = Look()
        page("karte", 2, false, connected.copy(firmware = "2.21.0"), true, look = Customizer.State(look), change = { look = it(look) }) {
            compose.onNodeWithText("Dreht sich in Fahrtrichtung").performScrollTo().performClick(); assertFalse(look.mapTurn)
            compose.onNodeWithText("Dunkel").performScrollTo().performClick(); assertEquals(2, look.mapLook)
        }
        assertEquals(look, Look.from(org.json.JSONObject(look.fields())))
    }
    @Test fun karteAlteUhr() { page("karte-alt", 2, true, connected.copy(firmware = "2.20.0"), true, look = Customizer.State(Look())) { compose.onNodeWithText("Dreht sich in Fahrtrichtung").assertDoesNotExist() } }
    @Test fun anpassen() {
        var look = Look(bg = "d0000001")
        page("anpassen", 2, true, fresh, true, look = Customizer.State(look), change = { look = it(look) }) {
            compose.onNodeWithText("Digital").performScrollTo().performClick(); assertEquals(Look.DIGITAL, look.face)
            compose.onNodeWithContentDescription("Bild 2").performScrollTo().performClick(); assertEquals("d0000002", look.bg)
            compose.onNodeWithText("Wetter").performScrollTo().performClick(); assertFalse(look.weather)
            compose.onNodeWithText("Neue Antwort").performScrollTo().performTextInput("Komme später 🙂")
            compose.onNodeWithText("Emojis kann die Uhr nicht anzeigen.").assertExists()
            compose.onNodeWithText("Hinzufügen").performScrollTo().performClick(); assertEquals("Komme später", look.replies.last())
            compose.onNodeWithContentDescription("Nein löschen").performScrollTo().performClick(); assertFalse("Nein" in look.replies)
            compose.onNodeWithText("Zeiger").performScrollTo().performClick()
            compose.onNodeWithContentDescription("Farbe #FF3040").performScrollTo().performClick(); assertEquals(0xFF3040, look.hands)
            compose.onNodeWithContentDescription("Schrittziel").performScrollTo().performSemanticsAction(androidx.compose.ui.semantics.SemanticsActions.SetProgress) { it(12340f) }
            assertEquals(12500, look.goal)
            compose.onNodeWithText("Hintergrund").performScrollTo()
        }
    }
    @Test fun farben() = page("farben", 2, false, fresh.copy(connected = false, asleep = true), true, look = Customizer.State(Look(Look.SIMPLE, 0xFF4F9A, 0xFFC62E, 0xFFFFFF, "d0000003"), true)) {
        compose.onNodeWithText("Wird übernommen, sobald die Uhr wach ist.").assertIsDisplayed()
        compose.onNodeWithText("Ringe und Rahmen").performScrollTo().performClick()
        compose.onNodeWithText("Farben").performScrollTo()
    }
    @Test fun antworten() = page("antworten", 2, true, fresh, true) { compose.onNodeWithText("Vibration").performScrollTo() }
    @Test fun digital() = page("digital", 2, true, fresh, true, look = Customizer.State(Look(Look.DIGITAL, 0xFFFFFF, bg = "d0000005"), true, 0.4f)) { compose.onNodeWithText("Digitalzeit").assertDoesNotExist() }
    @Test fun alteFirmware() = page("alte-firmware", 2, true, connected.copy(firmware = "2.2.0"), true) { compose.onNodeWithText("Uhr aktualisieren").performClick(); compose.onNodeWithText("Software der Uhr").assertIsDisplayed() }
    @Test fun ausschnitt() {
        page("ausschnitt", 2, true, fresh, true, photo = Pictures(app).bitmap("d0000002")) { compose.onNodeWithText("Als Hintergrund verwenden").assertIsDisplayed() }
        val cut = Cut(4000, 1000)
        fun near(l: Float, t: Float, r: Float, b: Float) = cut.area.let { assertEquals(l, it.left, 1f); assertEquals(t, it.top, 1f); assertEquals(r, it.right, 1f); assertEquals(b, it.bottom, 1f) }
        near(1591.6f, 0f, 2408.4f, 1000f)
        cut.move(9f, 9f, 1f); near(0f, 0f, 816.7f, 1000f)
        cut.move(-99f, -99f, 2f); near(3591.6f, 500f, 4000f, 1000f)
        cut.move(0f, 0f, 0.01f); near(3183.3f, 0f, 4000f, 1000f)
    }
    @Test fun `Bilder haben das Format der Uhr`() {
        val pictures = Pictures(app)
        for (id in Pictures.DESIGNS.keys) assertEquals(410 * 502 * 2, pictures.pixels(id).size)
        val red = Bitmap.createBitmap(410, 502, Bitmap.Config.ARGB_8888).apply { eraseColor(0xFFFF0000.toInt()) }
        assertEquals(listOf(0xF8, 0x00), Pictures.raw(red).take(2).map { it.toInt() and 255 })
        val a = pictures.add(red, android.graphics.RectF(0f, 0f, 205f, 251f))
        assertTrue(a.matches(Regex("[0-9a-f]{8}"))); assertEquals(listOf(a), pictures.own())
        assertEquals("gleiches Bild, gleicher Name", a, pictures.add(red, android.graphics.RectF(0f, 0f, 410f, 502f)))
        assertTrue(Pictures.raw(red).contentEquals(pictures.pixels(a)))
        assertNull(pictures.bitmap("../../x"))
        pictures.remove(a); assertTrue(pictures.own().isEmpty())
        assertThrows(Problem::class.java) { pictures.pixels(a) }
    }
    // ---------- Apps, Wecker, Notizen ----------
    private val newest get() = connected.copy(firmware = "2.5.0")
    /** Wie die Uhr: Jede Änderung ist gleich wieder zu sehen. */
    private fun store(name: String, dark: Boolean, first: Look, watch: WatchState = newest, scale: Float = 1f, tab: Int = 1, then: (() -> Look) -> Unit) {
        val state = mutableStateOf(first)
        live = state
        page(name, tab, dark, watch, true, scale = scale, change = { state.value = Look.from(org.json.JSONObject(it(state.value).fields())) }) { then { state.value } }
        live = null
    }
    private fun part(name: String) { compose.onNode(hasText(name) and SemanticsMatcher.expectValue(androidx.compose.ui.semantics.SemanticsProperties.Role, androidx.compose.ui.semantics.Role.RadioButton)).performClick() }
    private var live: androidx.compose.runtime.State<Look>? = null
    @Test fun apps() = store("apps", true, Look()) { look ->
        compose.onNodeWithContentDescription("Musik entfernen").performScrollTo().performClick(); assertFalse("music" in look().apps)
        compose.onNodeWithContentDescription("Mehr entfernen").assertDoesNotExist()
        compose.onNodeWithContentDescription("Würfel hinzufügen").performScrollTo().performClick()
        assertEquals(listOf("messages", "ai", "nav", "speed", "timer", "timers", "alarm", "light", "files", "web", "recorder", "dice", "more", "settings"), look().apps)
        // Ziehen: Gemini zwei Plätze nach unten, dann ganz nach oben hinaus
        fun drag(app: String, rows: Float) { compose.onNodeWithContentDescription("$app verschieben").performScrollTo().performTouchInput { down(center); val d = 64 * density * rows; repeat(20) { moveBy(androidx.compose.ui.geometry.Offset(0f, d / 20 + if (it == 0) (if (d > 0) 1 else -1) * viewConfiguration.touchSlop else 0f)) }; up() }; compose.waitForIdle() }
        drag("Gemini", 2f); assertEquals(listOf("messages", "nav", "speed", "ai", "timer"), look().apps.take(5))
        drag("Gemini", -9f); assertEquals(listOf("ai", "messages", "nav"), look().apps.take(3))
        val down = compose.onNode(hasAnyDescendant(hasContentDescription("Gemini verschieben")) and SemanticsMatcher.keyIsDefined(androidx.compose.ui.semantics.SemanticsActions.CustomActions), true)
            .fetchSemanticsNode().config[androidx.compose.ui.semantics.SemanticsActions.CustomActions]
        assertEquals(listOf("Nach unten"), down.map { it.label }); compose.runOnUiThread { down[0].action() }; compose.waitForIdle()
        assertEquals(listOf("messages", "ai", "nav"), look().apps.take(3))
        compose.onNodeWithText("Auf der Uhr").performScrollTo()
    }
    /** Eine App, die diese Handy-App nicht kennt: Name, Text, Farbe und Symbol kommen von der Uhr. */
    @Test fun appsVonDerUhr() {
        val known = WatchApp.BUILT_IN.map { org.json.JSONObject().put("id", it.id).put("n", it.name).put("a", it.about).put("c", "%06X".format(it.color)) }
        val new = org.json.JSONObject().put("id", "herz").put("n", "Herz").put("a", "Eine App von morgen").put("c", "C2185B").put("p", "M12,20c-9,-6 -9,-14 -4,-14c2,0 4,2 4,3c0,-1 2,-3 4,-3c5,0 5,8 -4,14z")
        val plain = org.json.JSONObject().put("id", "ohne").put("n", "Zebra").put("a", "Ohne Symbol").put("c", "3D6E8F")
        WatchApp.fromWatch = WatchApp.parse(org.json.JSONObject().put("v", org.json.JSONArray(known + new + plain)))
        store("apps-uhr", true, Look()) { look ->
            compose.onNodeWithContentDescription("Herz hinzufügen").performScrollTo().performClick()
            assertEquals(listOf("recorder", "herz", "more", "settings"), look().apps.takeLast(4))
            compose.onNodeWithContentDescription("Zebra hinzufügen").performScrollTo()
            compose.onNodeWithText("Herz").assertExists()
        }
    }
    @Test fun appsHell() = store("apps-hell", false, Look(), newest.copy(connected = false, asleep = true)) { compose.onNodeWithContentDescription("Snake hinzufügen").performScrollTo() }
    @Test fun appsGross() = store("apps-gross", true, Look(), scale = 2f) { compose.onNodeWithContentDescription("Navigation verschieben").assertExists() }
    @Test fun appsAlt() = page("apps-alt", 1, true, connected.copy(firmware = "2.4.1"), true) { compose.onNodeWithText("Uhr aktualisieren").performClick(); compose.onNodeWithText("Software der Uhr").assertIsDisplayed() }
    @Test fun appsOhneUhr() = page("apps-ohne", 1, true, WatchState(), true, look = Customizer.State()) { compose.onNodeWithText("Uhr aktualisieren").assertDoesNotExist() }
    @Test fun wecker() = store("wecker", true, Look(alarms = listOf(WakeTime(390, 31), WakeTime(540, 96, false)))) { look ->
        part("Wecker")
        compose.onNodeWithContentDescription("Wecker 09:00").performClick(); assertTrue(look().alarms[1].on)
        compose.onNodeWithText("Neuer Wecker").performClick(); compose.onNodeWithContentDescription("Mittwoch").performClick()
        compose.onNodeWithText("Speichern").performScrollTo().performClick(); assertEquals(listOf(390, 420, 540), look().alarms.map { it.minutes }); assertEquals(WakeTime(420, 4), look().alarms[1])
        compose.onNodeWithText("09:00").performClick(); compose.onNodeWithText("Löschen").performScrollTo().performClick(); assertEquals(2, look().alarms.size)
        compose.onNodeWithText("06:30").performClick(); compose.onNodeWithContentDescription("Freitag").performClick(); compose.onNodeWithText("Speichern").performScrollTo().performClick()
        assertEquals("390:15:1\n420:4:1", look().fields()["alarms"])
    }
    @Test fun weckerNeu() = store("wecker-neu", false, Look()) { part("Wecker"); compose.onNodeWithText("Neuer Wecker").performClick(); compose.waitForIdle(); compose.onNodeWithText("Speichern").assertExists(); dialog = true }
    @Test fun notizen() = store("notizen", true, Look(notes = listOf(Memo(false, "Milch"), Memo(true, "Brot"), Memo(false, "Kaffee")))) { look ->
        part("Notizen")
        compose.onNodeWithText("Neue Notiz").performTextInput("Käse 🧀 0 Prozent"); compose.onNodeWithText("Auf der Uhr steht: Käse 0 Prozent").assertExists()
        compose.onNodeWithText("Hinzufügen").performClick(); assertEquals(Memo(false, "Käse 0 Prozent"), look().notes.last())
        compose.onNodeWithText("Milch").performClick(); assertTrue(look().notes[0].done)
        compose.onNodeWithContentDescription("Kaffee löschen").performScrollTo().performClick(); assertEquals("1Milch\n1Brot\n0Käse 0 Prozent", look().fields()["notes"])
    }
    @Test fun `Notizen passen in eine Zeile der Uhr`() {
        val long = Look.noteText("ä".repeat(500)); assertEquals(158, long.toByteArray().size)
        assertEquals("a b", Look.noteText(" a\nb "))
        var notes = emptyList<Memo>()
        while (Look.fits(notes + Memo(false, long))) notes = notes + Memo(false, long)
        assertTrue("${notes.size}", notes.size in 9..19); assertTrue(Protocol.line("config", "notes" to Look(notes = notes).fields()["notes"]).length <= Protocol.MAX_LINE)
        assertFalse(Look.fits(List(21) { Memo(false, "a") })); assertTrue(Look.fits(List(20) { Memo(false, "a".repeat(159)) }))
        val all = Look(alarms = listOf(WakeTime(0, 127, false)), notes = notes, apps = listOf("2048", "more", "settings"))
        assertEquals(all, Look.from(org.json.JSONObject(all.fields())))
        assertTrue(Look.from(org.json.JSONObject("""{"alarms":"5:200:1\n1500:0:1\nx","notes":"0"}""")).run { this.alarms.isEmpty() && this.notes.isEmpty() })
    }
    @Test fun `Apps passen zur Firmware`() {
        val code = File("../../SmartWatch/app.h").readText()
        val ids = Regex("APP_IDS\\[] = \\{([^}]*)}").find(code)!!.groupValues[1].split(',').map { it.trim().trim('"') }
        assertEquals(WatchApp.FIRMWARE, "2.5.0")
        val ui = File("../../SmartWatch/ui.cpp").readText()
        // Neue Apps stehen nur in der Firmware. Alles, was die Handy-App von ihnen zeigt, muss sie dort finden
        val rows = Regex("""\{ "([a-z0-9_-]+)", T_\w+, "([^"]+)", (?:nullptr|LV_\w+|"[^"]+"), 0x([0-9A-F]{6}), "([^"]+)"(?:, "([^"]+)")? }""").findAll(ui).map { it.groupValues }.associateBy { it[1] }
        assertEquals(ids.toSet(), rows.keys); assertTrue(ids.containsAll(WatchApp.BUILT_IN.map { it.id }))
        val sent = WatchApp.parse(org.json.JSONObject().put("v", org.json.JSONArray(ids.map { id -> rows[id]!!.let { org.json.JSONObject().put("id", id).put("n", it[2]).put("c", it[3]).put("a", it[4]).put("p", it[5]) } })))!!
        assertEquals(ids, sent.map { it.id }); for (a in sent) assertTrue("${a.id}: Symbol fürs Handy", a.icon != 0 || a.drawn != null)
        assertEquals(listOf("b", "a"), WatchApp.move(listOf("a", "b"), 0, 9)); assertEquals(listOf("more", "ai", "dice"), WatchApp.add(listOf("more", "ai"), "dice"))
    }
    @Test fun `Vorhersage und Termine`() {
        val zone = java.time.ZoneId.of("Europe/Zurich")
        val json = """{"daily":{"time":["2026-12-28","2026-12-29","2026-12-30"],"weather_code":[61,0,null],"temperature_2m_min":[-1.6,0.4,1],"temperature_2m_max":[2.5,7,null],"precipitation_probability_max":[80,null,5]}}"""
        assertEquals("GB({\"t\":\"forecast\",\"days\":\"1798455600|Regen|-2|3|80\\n1798542000|Klar|0|7|\"})\n", Weather.forecast(json, zone))
        assertEquals("GB({\"t\":\"events\",\"ok\":false})\n", Agenda.line(null, zone))
        val day = 1798416000_000L                                        // 28.12.2026, 0 Uhr Weltzeit
        val line = Agenda.line(listOf(Agenda.Event(day + 36000_000, day + 39600_000, false, "Zahnarzt | Dr. X 🦷"), Agenda.Event(day, day + 86400_000, true, "")), zone)
        assertEquals("GB({\"t\":\"events\",\"ok\":true,\"list\":\"1798412400|1798498800|1|Ohne Titel\\n1798452000|1798455600|0|Zahnarzt / Dr. X\"})\n", line)
        assertTrue(Agenda.line(List(90) { Agenda.Event(day, day, false, "ü".repeat(99)) }, zone).length <= Protocol.MAX_LINE)
        shadowOf(app as android.app.Application).denyPermissions(android.Manifest.permission.READ_CALENDAR)
        assertTrue("\"ok\":false" in kotlinx.coroutines.runBlocking { Agenda.load(app) })
    }
    @Test fun `Ausloeser der Kamera finden`() {
        fun i(id: String, d: String) = Item("", d, id, true, false)
        val google = listOf(i("com.google.android.GoogleCamera:id/thumbnail_button", "Zuletzt aufgenommenes Foto"), i("com.google.android.GoogleCamera:id/shutter_button", "Foto aufnehmen"), i("x:id/mode", "Video"))
        assertSame(google[1], ScreenText.shutter(google)); assertNull(ScreenText.shutter(google - google[1]))
        assertEquals("Take photo", ScreenText.shutter(listOf(i("", "Settings"), i("", "Take photo")))!!.description)
    }
    // ---------- Akku, Schritte, Sperre ----------
    private val watch26 get(): WatchState {
        val m = System.currentTimeMillis() / 60_000
        val charges = (0..330).map { i -> val h = i / 2.0; val on = h in 40.0..42.0 || h in 105.0..107.0
            Charge(m - (330 - i) * 30L, (if (h < 40) 95 - h * 1.9 else if (on) 60.0 + (h % 5) * 15 else if (h < 105) 100 - (h - 42) * 1.3 else 98 - (h - 107) * 1.1).toInt().coerceIn(3, 100), on) }
        val steps = (0L..75L).associate { StepHistory.key(LocalDate.now().minusDays(it)) to (3200 + it.toInt() * 1337 % 9500) }
        return connected.copy(firmware = "2.6.0", steps = steps, charges = charges)
    }
    @Test fun verlauf() = page("verlauf", 0, true, watch26, true) {
        compose.onNodeWithText("Reicht noch etwa", true).performScrollTo().assertExists()
        compose.onNodeWithText("Von 80 % auf 20 %", true).performScrollTo().assertExists(); compose.onNodeWithText("46 Std.", true).assertExists()
        compose.onNodeWithContentDescription("Akkuverlauf", true).performScrollTo().performTouchInput { click(androidx.compose.ui.geometry.Offset(width * 0.5f, height * 0.5f)) }
        compose.onNodeWithText("Reicht noch etwa", true).assertDoesNotExist()
        compose.onNodeWithText("7 Tage").performClick(); compose.onNodeWithText("Reicht noch etwa", true).assertExists()
        compose.onNodeWithContentDescription("Woche danach").assertIsNotEnabled()
        compose.onNodeWithContentDescription("Woche davor").performScrollTo().performClick(); compose.onNodeWithText("Letzte Woche").assertExists()
        compose.onNodeWithContentDescription("Schritte pro Tag", true).performScrollTo().performTouchInput { click(androidx.compose.ui.geometry.Offset(width - 5f, height * 0.5f)) }
        compose.onNodeWithText("Sonntag", true).assertExists()
    }
    @Test fun akkuGeschaetzt() = page("akku-geschaetzt", 0, false, watch26.copy(charges = watch26.charges.filter { it.minute < watch26.charges[50].minute && it.percent < 75 }), true) { compose.onNodeWithText("Geschätzt aus 74 % auf", true).performScrollTo().assertExists(); compose.onNodeWithContentDescription("Akkuverlauf", true).assertDoesNotExist() }
    @Test fun akkuZuWenig() = page("akku-zu-wenig", 0, true, watch26.copy(charges = watch26.charges.takeLast(3)), true, scale = 2f) { compose.onNodeWithText("Steht hier, sobald", true).performScrollTo().assertExists() }
    @Test fun verlaufMonat() = page("verlauf-monat", 0, false, watch26, true, scale = 1.3f) { compose.onNodeWithText("Monat").performScrollTo().performClick(); compose.onNodeWithContentDescription("Monat davor").performClick(); compose.onNodeWithText("7 Tage").performScrollTo() }
    @Test fun verlaufGross() = page("verlauf-gross", 0, true, watch26, true, scale = 2f) { compose.onNodeWithText("Schritte").performScrollTo(); compose.onNodeWithContentDescription("Schritte pro Tag", true).performScrollTo() }
    @Test fun sperre() {
        var pin = ""; var lost = false; var wake = false
        val state = mutableStateOf(WatchLock.State())
        lockPage = { LockPage(state.value, wake, { pin = it; state.value = WatchLock.State(true, false, true) }, { state.value = WatchLock.State() }, { lost = it; state.value = state.value.copy(lost = it) }, { wake = it }) }
        page("sperre", 0, true, watch26, true) {
            compose.onNodeWithText("Uhr jetzt sperren").assertDoesNotExist()
            compose.onNodeWithText("PIN festlegen").performScrollTo().performClick()
            compose.onNodeWithText("PIN").performTextInput("47 11"); compose.onNodeWithText("Speichern").assertIsNotEnabled()
            compose.onNodeWithText("PIN wiederholen").performTextInput("4712"); compose.onNodeWithText("Speichern").assertIsNotEnabled()
            compose.onNodeWithText("PIN wiederholen").performTextReplacement("4711"); compose.onNodeWithText("Speichern").performClick(); assertEquals("4711", pin)
            compose.onNodeWithText("Uhr jetzt sperren").performScrollTo().performClick(); assertTrue(lost)
            compose.onNodeWithText("Bei jedem Einschalten sperren").performClick(); assertTrue(wake)
        }
    }
    @Test fun sperreAlt() = page("sperre-alt", 0, true, connected.copy(firmware = "2.5.0"), true) { compose.onNodeWithText("Sperre").assertDoesNotExist() }
    @Test fun `Sperre wartet auf die Uhr`() {
        assertEquals("lock.cpp rechnet gleich", LOCK_HASH, WatchLock.hash("ab12", "4711"))
        val store = app.getSharedPreferences("t", 0); val lines = mutableListOf<String>(); var ready = false
        val lock = WatchLock(store) { line -> ready.also { if (it) lines += line } }
        fun report(pin: Boolean, lost: Boolean, l: WatchLock = lock) = l.report(org.json.JSONObject("""{"t":"lock","pin":$pin,"lost":$lost}"""))
        lock.setLost(true); lock.setPin("123"); lock.setPin("12a4"); assertEquals(WatchLock.State(), lock.state.value)
        lock.setPin("4711"); lock.setLost(true); assertEquals(WatchLock.State(true, true, true), lock.state.value)
        assertFalse("PIN steht nirgends", store.all.values.any { "4711" in it.toString() })
        // Nach einem Neustart der App meldet sich die Uhr
        val again = WatchLock(store) { line -> ready.also { if (it) lines += line } }
        ready = true; report(false, false, again)
        assertEquals(1, lines.size); assertTrue(lines[0], Regex("GB\\(\\{\"t\":\"lock\",\"salt\":\"[0-9a-f]{16}\",\"hash\":\"[0-9a-f]{64}\",\"lost\":true}\\)\n").matches(lines[0]))
        report(true, true, again); assertEquals(WatchLock.State(true, true, false), again.state.value); assertEquals(1, lines.size)
        // An der Uhr entsperrt
        report(true, false, again); assertEquals(WatchLock.State(true, false, false), again.state.value)
        again.removePin(); assertTrue("\"hash\":\"\"" in lines[1]); report(false, false, again); assertEquals(WatchLock.State(), again.state.value)
    }

    // ---------- Timer, Zifferblätter, Ruhezeit, Sicherung ----------
    @Test fun timer() = store("timer", true, Look(), watch26) { look ->
        part("Timer")
        compose.onNodeWithText("Neuer Timer").performClick(); compose.onNodeWithText("Name, zum Beispiel Pasta").performTextInput("Tee: grün 🍵")
        compose.onNodeWithText("Min.").performTextReplacement("0"); compose.onNodeWithText("Speichern").assertIsNotEnabled()
        compose.onNodeWithText("Min.").performTextReplacement("3"); compose.onNodeWithText("Speichern").performClick()
        assertEquals("540:Pasta\n2700:Wäsche\n180:Tee: grün", look().fields()["timers"])
        compose.onNodeWithText("Wäsche").performClick(); compose.onNodeWithText("Löschen").performScrollTo().performClick(); assertEquals(2, look().timers.size)
    }
    @Test fun timerNeu() = store("timer-neu", false, Look(), watch26) { part("Timer"); compose.onNodeWithText("Neuer Timer").performClick(); compose.waitForIdle(); dialog = true }
    @Test fun timerGross() = store("timer-gross", true, Look(), watch26, 2f) { part("Timer"); compose.onNodeWithText("Neuer Timer").assertExists() }
    @Test fun timerAlt() = store("timer-alt", true, Look()) { part("Timer"); compose.onNodeWithText("Uhr aktualisieren").assertExists(); part("Apps"); compose.onNodeWithContentDescription("Würfel hinzufügen").assertExists() }
    private fun drag(from: Pair<Int, Int>, to: Pair<Int, Int>) = compose.onNodeWithContentDescription("Zifferblatt zum Gestalten").performTouchInput {
        val f = width / 410f; val a = androidx.compose.ui.geometry.Offset(from.first * f, from.second * f); val b = androidx.compose.ui.geometry.Offset(to.first * f, to.second * f)
        down(a); repeat(10) { moveTo(a + (b - a) * ((it + 1) / 10f)) }; up()
    }
    @Test fun gestalten() = store("gestalten", true, Look(Look.DIGITAL, bg = "d0000001"), watch26, tab = 2) { look ->
        compose.onNodeWithText("Termine").performScrollTo().performClick(); assertEquals(Look.AGENDA, look().face)
        compose.onNodeWithText("Digital").performScrollTo().performClick()
        compose.onNodeWithText("Selbst gestalten").performClick()
        drag(205 to 170, 215 to 100)                                        // 10 neben der Mitte rastet nicht ein
        compose.onNodeWithText("+ Wecker").performScrollTo().performClick(); compose.onNodeWithText("Gross").performClick()
        compose.onNodeWithContentDescription("Farbe #FF7A00").performScrollTo().performClick()
        drag(205 to 430, 208 to 220)                                        // rastet in der Mitte ein, das breite ausgewählte Element hat Vorrang
        compose.onAllNodesWithText("Schritte").onLast().performScrollTo().performClick(); compose.onNodeWithText("Schritte entfernen").performClick()
        compose.onNodeWithText("Speichern").performClick(); compose.onNodeWithText("Mein Zifferblatt").performTextReplacement("Büro"); compose.onAllNodesWithText("Speichern").onLast().performClick()
        val face = look().faces.single(); assertEquals("Büro", face.name); assertEquals(Look.CUSTOM, look().face)
        assertEquals(listOf('T', 'D', 'B', 'A'), face.items.map { it.kind })
        face.items[0].let { assertEquals(215f, it.x.toFloat(), 1.5f); assertEquals(100f, it.y.toFloat(), 1.5f) }
        assertEquals(FaceLayout.Item('A', 205, 430, 3, "FF7A00"), face.items[3].copy(y = 430)); assertEquals(220f, face.items[3].y.toFloat(), 1.5f)
        compose.onNodeWithText("Bearbeiten").performClick(); compose.onAllNodesWithText("Datum").onLast().performScrollTo().performClick(); compose.onNodeWithText("Datum entfernen").performClick()
        compose.onNodeWithText("Abbrechen").performClick(); compose.onNodeWithText("Verwerfen").performClick(); assertEquals(4, look().faces.single().items.size)
        compose.onAllNodesWithText("Löschen").onFirst().performClick(); compose.onNodeWithText("„Büro“ löschen?").assertExists(); compose.onNodeWithText("Abbrechen").performClick()
        compose.onNodeWithText("Zifferblatt").performScrollTo()
    }
    private val mine = FaceLayout.parse("Büro|R,205,251,3,r;I,205,251,3,F0F0F0;H,205,200,2,h;E,205,340,2,FFFFFF;A,205,385,1,t;D,205,90,2,t;M,120,430,1,FF7A00;B,290,430,1,t")!!
    @Test fun editor() = store("editor", true, Look(bg = "d0000002").keep(null, mine), watch26, tab = 2) { compose.onNodeWithText("Bearbeiten").performClick(); compose.onNodeWithText("Termin").performScrollTo().performClick(); compose.waitForIdle(); dialog = true }
    @Test fun editorHell() = store("editor-hell", false, Look().keep(null, FaceLayout.BUILT_IN[1]), watch26, 2f, 2) { compose.onNodeWithText("Bearbeiten").performClick(); compose.waitForIdle(); dialog = true }
    @Test fun editorFarbe() = store("editor-farbe", true, Look().keep(null, mine), watch26, tab = 2) { look ->
        compose.onNodeWithText("Bearbeiten").performClick(); compose.onNodeWithText("Eigene Farbe").performScrollTo().performClick(); compose.waitForIdle()
        compose.onNodeWithContentDescription("Sättigung").performSemanticsAction(androidx.compose.ui.semantics.SemanticsActions.SetProgress) { it(0f) }
        compose.onNodeWithText("Übernehmen").performClick(); compose.onNodeWithText("Speichern").performClick(); compose.onAllNodesWithText("Speichern").onLast().performClick()
        assertTrue(look().faces[0].items[0].color, Regex("([0-9A-F]{2})\\1\\1").matches(look().faces[0].items[0].color))
    }
    @Test fun ruhezeit() = store("ruhezeit", true, Look(face = Look.AGENDA, alarms = listOf(WakeTime(390, 127))), watch26, tab = 2) { look ->
        compose.onNodeWithText("Nachts in Ruhe lassen").performScrollTo().performClick(); assertTrue(look().quiet)
        compose.onNodeWithText("Bis 07:00").performScrollTo().performClick(); compose.onNodeWithText("Ruhezeit endet").assertExists(); compose.onNodeWithText("Speichern").performClick(); assertEquals(420, look().quietTo)
        compose.onNodeWithText("Von 22:00").performScrollTo()
    }
    @Test fun zifferblaetterGross() = store("zifferblaetter-gross", false, Look(face = Look.AGENDA + 2), watch26, 2f, 2) { compose.onNodeWithText("Zifferblatt").performScrollTo() }
    @Test fun ausschnittEigenes() = page("ausschnitt-eigenes", 2, true, watch26, true, look = Customizer.State(Look(alarms = listOf(WakeTime(420, 31))).keep(null, FaceLayout.BUILT_IN[0])), photo = Pictures(app).bitmap("d0000005"))
    @Test fun sicherung() {
        val pictures = Pictures(app); val store = app.getSharedPreferences("t", 0); store.edit().putBoolean("app:x.y", false).putString("steps", """{"20261201":5000}""").putString("address", "AA:BB").putString("lockPending", "geheim").commit()
        val photo = Bitmap.createBitmap(410, 502, Bitmap.Config.ARGB_8888).apply { eraseColor(0xFF224466.toInt()) }
        val id = pictures.add(photo, android.graphics.RectF(0f, 0f, 410f, 502f))
        val link = object : Customizer.Link { override val ready = false; override fun send(line: String) = false; override suspend fun picture(id: String, pixels: ByteArray, progress: (Float) -> Unit) {} }
        val scope = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.Dispatchers.Main)
        val custom = Customizer(store, scope, pictures, link); custom.report(org.json.JSONObject(Look().fields()))
        val file = File(app.filesDir, "akku-t.txt"); val log = BatteryLog(file); val m = System.currentTimeMillis() / 60_000 - 100; log.add("$m:70:0")
        val look = Look(bg = id, quiet = true, lockWake = true, timers = listOf(Countdown(5, "a:b")), notes = listOf(Memo(true, "Käse"))).keep(null, mine)
        custom.change { look }
        val text = Backup(store, pictures, custom, log).write()
        assertFalse("AA:BB" in text || "geheim" in text)
        // Neues Handy: nichts da, auch keine Uhr
        pictures.remove(id); store.edit().clear().commit(); file.delete()
        val log2 = BatteryLog(file); val custom2 = Customizer(store, scope, pictures, link); val backup = Backup(store, pictures, custom2, log2)
        val c = backup.read(text); assertEquals(look, c.look); assertEquals(setOf(id), c.pictures.keys)
        var steps = emptyMap<String, Int>(); backup.apply(c) { steps = it }
        assertEquals(mapOf("20261201" to 5000), steps); assertEquals(1, log2.all.size); assertFalse(store.getBoolean("app:x.y", true)); assertTrue(pictures.own() == listOf(id))
        assertNull(custom2.state.value.look); custom2.report(org.json.JSONObject(Look().fields())); assertEquals(look, custom2.state.value.look)
        for (bad in listOf("", "x", "[]", "{}", """{"type":"smartwatch-sicherung","version":2}""")) assertThrows(bad, Problem::class.java) { backup.read(bad) }
        val odd = backup.read("""{"type":"smartwatch-sicherung","version":1,"pictures":{"../../x":"aaaa","deadbeef":"aaaa","1234abcd":5},"steps":{"x":1,"20261201":"a"},"look":{"bg":"deadbeef","brightness":999,"apps":"x\nai","notes":"0a\n1"}}""")
        assertTrue(odd.pictures.isEmpty()); assertEquals("", odd.look!!.bg); assertEquals(100, odd.look!!.brightness); assertEquals(listOf("x", "ai", "more", "settings"), odd.look!!.apps); assertEquals(1, odd.look!!.notes.size)
        var applied = false
        backupPage = { BackupPage(c, apply = { applied = true }) }
        page("sicherung", 4, true, watch26, true) { compose.onNodeWithText("Wiederherstellen").performClick(); assertTrue(applied); compose.waitForIdle(); dialog = true }
        pictures.remove(id)
    }
    @OptIn(kotlinx.coroutines.ExperimentalCoroutinesApi::class)
    @Test fun `Neue Werte gehen zur Uhr oder warten auf sie`() {
        val store = app.getSharedPreferences("t", 0)
        val link = object : Customizer.Link {
            override var ready = true
            val lines = mutableListOf<String>(); val pictures = mutableListOf<String>(); var problem: String? = null; var lost = false
            override fun send(line: String) = ready.also { if (it) lines += line }
            override suspend fun picture(id: String, pixels: ByteArray, progress: (Float) -> Unit) {
                if (lost) ready = false
                problem?.let { throw IllegalStateException(it) }
                pictures += id; assertEquals(411640, pixels.size)
            }
        }
        val scope = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.Dispatchers.Main)
        fun idle() { repeat(100) { Thread.sleep(10); shadowOf(android.os.Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(10)) } }
        val custom = Customizer(store, scope, Pictures(app), link)
        custom.change { it.copy(face = 1) }; assertTrue("noch nichts bekannt", link.lines.isEmpty())
        custom.report(org.json.JSONObject("""{"t":"config","face":2,"hands":"FF7A00","goal":8000,"bg":"","replies":"Ja\nBin da"}"""))
        assertEquals(2, custom.state.value.look!!.face); assertEquals(0xFF7A00, custom.state.value.look!!.hands); assertEquals(listOf("Ja", "Bin da"), custom.state.value.look!!.replies)
        assertTrue(link.lines.single().contains("\"t\":\"images\"")); link.lines.clear()
        custom.change { it.copy(goal = 9000, replies = it.replies + "Grüsse") }; idle()
        assertEquals(1, link.lines.size); assertTrue(link.lines[0], "\"goal\":9000" in link.lines[0] && "\"replies\":\"Ja\\nBin da\\nGr\\u00fcsse\"" in link.lines[0] && "face" !in link.lines[0])
        assertFalse(custom.state.value.waiting); link.lines.clear()
        // Was nicht in eine Zeile passt, geht in mehreren
        val many = List(9) { Memo(false, "ä".repeat(79)) }
        custom.change { it.copy(notes = many, replies = List(8) { n -> "ö".repeat(70) + n }, alarms = listOf(WakeTime(420, 31))) }; idle()
        assertTrue(link.lines.size > 1 && link.lines.all { it.length <= Protocol.MAX_LINE }); for (k in listOf("notes", "replies", "alarms")) assertEquals(k, 1, link.lines.count { "\"$k\":" in it })
        assertFalse(custom.state.value.waiting); assertEquals(many, custom.state.value.look!!.notes); link.lines.clear()
        // Bild zuerst
        custom.change { it.copy(bg = "d0000004") }; idle()
        assertEquals(listOf("d0000004"), link.pictures); assertTrue(link.lines.single().contains("\"bg\":\"d0000004\"")); link.lines.clear()
        // Die Uhr lehnt ab: altes Bild bleibt, der Rest geht trotzdem
        link.problem = "Keine SD-Karte"
        custom.change { it.copy(bg = "d0000005", dim = 50) }; idle()
        assertEquals("d0000004", custom.state.value.look!!.bg); assertEquals("Keine SD-Karte", custom.state.value.error); assertTrue("\"dim\":50" in link.lines.single() && "bg" !in link.lines.single()); link.lines.clear()
        // Verbindung bricht ab: später weiter, auch nach einem Neustart der App
        link.lost = true
        custom.change { it.copy(bg = "d0000006") }; idle(); custom.change { it.copy(mph = true) }; idle()
        assertTrue(custom.state.value.waiting); assertTrue(link.lines.isEmpty()); assertEquals("d0000006", custom.state.value.look!!.bg)
        link.lost = false; link.problem = null; link.ready = true
        val again = Customizer(store, scope, Pictures(app), link)
        assertTrue(again.state.value.look!!.mph)
        again.report(org.json.JSONObject("""{"t":"config","face":0,"mph":false,"bg":"d0000004"}""")); idle()
        assertEquals("d0000006", link.pictures.last()); assertTrue("\"mph\":true" in link.lines.last()); assertFalse(again.state.value.waiting); assertEquals(0, again.state.value.look!!.face)
    }
    private companion object { const val LOCK_HASH = "7dca73552a1ed4919a65bff70ab51d0dc0274d38863c5c4b58d10e0454b37c3f" }
}
