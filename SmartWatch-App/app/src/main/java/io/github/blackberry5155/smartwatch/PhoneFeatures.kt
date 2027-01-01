package io.github.blackberry5155.smartwatch

import android.Manifest
import android.annotation.SuppressLint
import android.content.*
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.media.*
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.net.Uri
import android.os.*
import android.provider.CalendarContract
import android.provider.ContactsContract
import android.telecom.TelecomManager
import android.telephony.TelephonyManager
import android.view.KeyEvent
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.ZoneOffset
import java.util.Locale
import kotlin.math.roundToInt

fun Context.allowed(permission: String) = checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED

/** Leute aus dem Telefonbuch, die WhatsApp oder Signal haben. Beide Apps tragen das selbst bei den Kontakten ein. */
class Contacts(private val context: Context) {
    /** [name] ist eindeutig und steht so auf der Uhr, [title] heisst der Chat in WhatsApp oder Signal. */
    data class Entry(val app: ChatApp, val name: String, val title: String, val phone: String, val row: Long)
    data class Row(val app: ChatApp, val name: String, val contact: Long, val account: String, val row: Long)

    @Volatile var all: List<Entry> = emptyList(); private set
    val revision get() = if (all.isEmpty()) "" else Integer.toHexString(all.map { it.app.key + it.name }.hashCode()) + "-" + all.size

    fun load() {
        if (!context.allowed(Manifest.permission.READ_CONTACTS)) return
        val rows = mutableListOf<Row>()
        val columns = arrayOf(ContactsContract.Data._ID, ContactsContract.Data.MIMETYPE, ContactsContract.Data.DISPLAY_NAME_PRIMARY,
            ContactsContract.Data.DATA1, ContactsContract.Data.CONTACT_ID)
        runCatching {
            context.contentResolver.query(ContactsContract.Data.CONTENT_URI, columns, "${ContactsContract.Data.MIMETYPE} IN (?,?)",
                ChatApp.entries.map { it.mimeType }.toTypedArray(), ContactsContract.Data.DISPLAY_NAME_PRIMARY + " COLLATE LOCALIZED")?.use { c ->
                while (c.moveToNext())
                    rows += Row(ChatApp.entries.first { it.mimeType == c.getString(1) }, Protocol.watchName(c.getString(2)), c.getLong(4),
                        c.getString(3).orEmpty(), c.getLong(0))
            }
            all = unique(rows).take(MAX)
        }.onFailure { Log.add("Kontakte: ${it.javaClass.simpleName}") }
    }
    fun find(app: ChatApp, name: String) = all.firstOrNull { it.app == app && it.name == name }
    fun lines(): List<String> = all.map { Protocol.line("contact", "a" to it.app.ordinal, "n" to it.name) } +
        Protocol.line("contactsEnd", "r" to revision, "n" to all.size)

    companion object {
        private const val MAX = 600              // wie MAX_CONTACTS in der Firmware

        /** Heissen zwei Leute gleich, kommen die letzten Ziffern der Nummer dazu, damit nichts an die falsche Person geht. */
        fun unique(rows: List<Row>): List<Entry> {
            val list = rows.filter { it.name.isNotEmpty() }.distinctBy { Triple(it.app, it.name, it.contact) }
            val count = list.groupingBy { it.app to it.name }.eachCount()
            return list.map {
                val digits = it.account.substringBefore('@').filter(Char::isDigit)
                val name = if (count[it.app to it.name] == 1) it.name else it.name + " ..." + digits.takeLast(4).ifEmpty { it.row.toString() }
                // Andere Kennungen als eine Telefonnummer kann der Link zum Chat nicht öffnen
                Entry(it.app, Protocol.fit(name, 300), it.name, if ('@' !in it.account || it.account.endsWith("@s.whatsapp.net")) digits else "", it.row)
            }.distinctBy { it.app to it.name }
        }
    }
}

/** Reihenfolge wie enum ChatApp in der Firmware. */
enum class ChatApp(val key: String, val title: String, val packageName: String, val mimeType: String) {
    WHATSAPP("whatsapp", "WhatsApp", "com.whatsapp", "vnd.android.cursor.item/vnd.com.whatsapp.profile"),
    SIGNAL("signal", "Signal", "org.thoughtcrime.securesms", "vnd.android.cursor.item/vnd.org.thoughtcrime.securesms.contact")
}

class Calls(private val context: Context, private val send: (String) -> Unit, private val changed: (ringing: Boolean) -> Unit) : BroadcastReceiver() {
    var ringing = false; private set
    private var active = false
    private var who = ""

    fun start() = context.registerReceiver(this, IntentFilter(TelephonyManager.ACTION_PHONE_STATE_CHANGED), Context.RECEIVER_EXPORTED)
    fun stop() = context.unregisterReceiver(this)
    /** Nach dem Verbinden: Die Uhr weiss nicht, was inzwischen war. */
    fun report() { if (ringing) call("incoming") else if (!active) call("end") }

    @Suppress("DEPRECATION")
    override fun onReceive(c: Context, intent: Intent) {
        val number = intent.getStringExtra(TelephonyManager.EXTRA_INCOMING_NUMBER)
        when (intent.getStringExtra(TelephonyManager.EXTRA_STATE)) {
            TelephonyManager.EXTRA_STATE_RINGING -> {
                // Android meldet jeden Anruf zweimal, die Nummer steht nur in einer der Meldungen
                val name = number?.let { lookup(it) } ?: "Unbekannt"
                if (!ringing || (number != null && name != who)) { who = name; call("incoming") }
                ringing = true
            }
            TelephonyManager.EXTRA_STATE_OFFHOOK -> {
                if (ringing) call("start")
                else if (!active) { who = number?.let { lookup(it) } ?: "Anruf"; call("outgoing") }
                ringing = false
                active = true
            }
            TelephonyManager.EXTRA_STATE_IDLE -> {
                if (ringing || active) call("end")
                ringing = false
                active = false
                who = ""
            }
        }
        changed(ringing)
    }
    private fun call(cmd: String) = send(Protocol.line("call", "cmd" to cmd, "name" to Protocol.fit(who, 200)))

    private fun lookup(number: String): String {
        if (number.isEmpty()) return "Unbekannt"
        val uri = Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, Uri.encode(number))
        return runCatching {
            context.contentResolver.query(uri, arrayOf(ContactsContract.PhoneLookup.DISPLAY_NAME), null, null, null)
                ?.use { if (it.moveToFirst()) Protocol.watchName(it.getString(0)) else null }
        }.getOrNull()?.ifEmpty { null } ?: number
    }

    @SuppressLint("MissingPermission")
    @Suppress("DEPRECATION")
    fun act(action: String) {
        if (!context.allowed(Manifest.permission.ANSWER_PHONE_CALLS)) return Log.add("Anruf: Berechtigung fehlt")
        val telecom = context.getSystemService(TelecomManager::class.java)
        if (action == "ACCEPT") telecom.acceptRingingCall() else telecom.endCall()
    }
}

class Music(private val context: Context, private val send: (String) -> Unit) {
    private val manager = context.getSystemService(MediaSessionManager::class.java)
    private val listener = ComponentName(context, NotificationWatcher::class.java)
    private var controller: MediaController? = null
    private var last = ""
    private val changed = MediaSessionManager.OnActiveSessionsChangedListener { pick(it.orEmpty()) }
    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = report()
        override fun onPlaybackStateChanged(state: PlaybackState?) = report()
    }

    fun start() {
        runCatching {
            manager.removeOnActiveSessionsChangedListener(changed)
            manager.addOnActiveSessionsChangedListener(changed, listener, Handler(Looper.getMainLooper()))
            pick(manager.getActiveSessions(listener))
        }.onFailure { Log.add("Musik: Zugriff auf Mitteilungen fehlt") }
    }
    private fun pick(list: List<MediaController>) {
        controller?.unregisterCallback(callback)
        controller = list.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING } ?: list.firstOrNull()
        controller?.registerCallback(callback, Handler(Looper.getMainLooper()))
        report()
    }
    fun report(always: Boolean = false) {
        val m = controller?.metadata
        val info = Protocol.line("musicinfo",
            "artist" to Protocol.fit(Protocol.watchName(m?.getString(MediaMetadata.METADATA_KEY_ARTIST) ?: m?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)), 400),
            "track" to Protocol.fit(Protocol.watchName(m?.getString(MediaMetadata.METADATA_KEY_TITLE)), 400)) +
            Protocol.line("musicstate", "state" to if (controller?.playbackState?.state == PlaybackState.STATE_PLAYING) "play" else "pause")
        if (info == last && !always) return
        last = info
        send(info)
    }
    fun act(action: String) {
        val audio = context.getSystemService(AudioManager::class.java)
        val controls = controller?.transportControls
        fun key(code: Int) { for (a in intArrayOf(KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP)) audio.dispatchMediaKeyEvent(KeyEvent(a, code)) }
        when (action) {
            "volumeup" -> audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_RAISE, 0)
            "volumedown" -> audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_LOWER, 0)
            "next" -> controls?.skipToNext() ?: key(KeyEvent.KEYCODE_MEDIA_NEXT)
            "previous" -> controls?.skipToPrevious() ?: key(KeyEvent.KEYCODE_MEDIA_PREVIOUS)
            "playpause" ->
                if (controller?.playbackState?.state == PlaybackState.STATE_PLAYING) controls?.pause()
                else controls?.play() ?: key(KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE)
        }
    }
}

/** GPS für die Uhr (Karte, Tacho) und für die Navigation. Läuft nur, solange es jemand braucht. */
class Gps(private val context: Context, private val send: (String) -> Unit) : LocationListener {
    private val manager = context.getSystemService(LocationManager::class.java)
    private var on = false
    private var watch = false
    /** Die laufende Navigation. */
    var follow: ((Location) -> Unit)? = null; private set

    /** Die Uhr will Positionen. */
    fun power(wanted: Boolean) { watch = wanted; update() }
    fun follow(use: ((Location) -> Unit)?) { follow = use; update() }

    val allowed get() = context.allowed(Manifest.permission.ACCESS_FINE_LOCATION)
    val enabled get() = manager.isLocationEnabled

    /** Letzte bekannte Position, höchstens [age] Sekunden alt. */
    @SuppressLint("MissingPermission")
    fun last(age: Int): Location? = if (!allowed) null else manager.getProviders(true).mapNotNull { runCatching { manager.getLastKnownLocation(it) }.getOrNull() }
        .filter { (SystemClock.elapsedRealtimeNanos() - it.elapsedRealtimeNanos) / 1_000_000_000 <= age }.minByOrNull { it.accuracy }

    /** Wartet auf eine frische Position, null: keine gefunden. */
    @SuppressLint("MissingPermission")
    suspend fun here(): Location? {
        last(20)?.let { if (it.accuracy < 60) return it }
        if (!allowed) return null
        val found = kotlinx.coroutines.channels.Channel<Location>(kotlinx.coroutines.channels.Channel.UNLIMITED)
        val stop = android.os.CancellationSignal()
        for (p in manager.getProviders(true)) if (p != LocationManager.PASSIVE_PROVIDER) runCatching { manager.getCurrentLocation(p, stop, context.mainExecutor) { l -> if (l != null) found.trySend(l) } }
        var best: Location? = null
        try {
            kotlinx.coroutines.withTimeoutOrNull(20_000) { while (best == null || best!!.accuracy > 60) { val l = found.receive(); if (best == null || l.accuracy < best!!.accuracy) best = l } }
        } finally { stop.cancel() }
        return best ?: last(300)
    }

    @SuppressLint("MissingPermission")
    private fun update() {
        val wanted = watch || follow != null
        if (wanted == on) return
        on = wanted
        if (!wanted) return manager.removeUpdates(this)
        if (!context.allowed(Manifest.permission.ACCESS_FINE_LOCATION)) { on = false; return Log.add("GPS: Berechtigung fehlt") }
        runCatching { manager.requestLocationUpdates(LocationManager.GPS_PROVIDER, 1000, 0f, this, Looper.getMainLooper()) }
            .onFailure { on = false; Log.add("GPS: ${it.javaClass.simpleName}") }
    }
    override fun onLocationChanged(l: Location) { if (watch) send(line(l)); follow?.invoke(l) }
    override fun onProviderDisabled(provider: String) = Unit
    override fun onProviderEnabled(provider: String) = Unit

    companion object {
        fun line(l: Location): String {
            fun f(v: Double, digits: Int) = String.format(Locale.ROOT, "%.${digits}f", v)
            return Protocol.line("gps", "lat" to Num(f(l.latitude, 6)), "lon" to Num(f(l.longitude, 6)),
                "alt" to if (l.hasAltitude()) Num(f(l.altitude, 1)) else null,
                "speed" to if (l.hasSpeed()) Num(f(l.speed * 3.6, 1)) else null,
                "course" to if (l.hasBearing()) Num(f(l.bearing.toDouble(), 0)) else null)
        }
    }
}
/** Zahl mit fester Schreibweise, damit [Protocol.line] sie nicht in Anführungszeichen setzt. */
class Num(private val text: String) { override fun toString() = text }

/** Wetter von open-meteo.com, ohne Konto. Der Standort geht auf etwa einen Kilometer gerundet dorthin. */
object Weather {
    fun text(code: Int) = when (code) {
        0 -> "Klar"; 1 -> "Meist klar"; 2 -> "Wolkig"; 3 -> "Bedeckt"; 45, 48 -> "Nebel"
        in 51..57 -> "Niesel"; in 61..67 -> "Regen"; in 71..77 -> "Schnee"; in 80..82 -> "Schauer"; 85, 86 -> "Schneeschauer"
        in 95..99 -> "Gewitter"; else -> ""
    }
    fun line(json: String): String {
        val now = JSONObject(json).getJSONObject("current")
        val kelvin = String.format(Locale.ROOT, "%.2f", now.getDouble("temperature_2m") + 273.15)
        return Protocol.line("weather", "temp" to Num(kelvin), "txt" to text(now.getInt("weather_code")))
    }

    /** Je Tag eine Zeile: Mittag dieses Tages, Text, Tiefst- und Höchstwert, Regen in Prozent. */
    fun forecast(json: String, zone: ZoneId = ZoneId.systemDefault()): String {
        val d = JSONObject(json).getJSONObject("daily")
        val days = d.getJSONArray("time")
        return Protocol.line("forecast", "days" to (0 until days.length()).mapNotNull { i ->
            fun number(name: String) = d.getJSONArray(name).optDouble(i).takeIf { !it.isNaN() }?.roundToInt()
            val low = number("temperature_2m_min"); val high = number("temperature_2m_max")
            if (low == null || high == null) return@mapNotNull null          // so weit reicht die Vorhersage nicht immer
            val noon = LocalDate.parse(days.getString(i)).atTime(12, 0).atZone(zone).toEpochSecond()
            "$noon|${text(number("weather_code") ?: -1)}|$low|$high|${number("precipitation_probability_max") ?: ""}"
        }.joinToString("\n"))
    }

    /** Die Zeilen für die Uhr; leer ohne Standort oder Internet. */
    @SuppressLint("MissingPermission")
    suspend fun load(context: Context): List<String> = withContext(Dispatchers.IO) {
        if (!context.allowed(Manifest.permission.ACCESS_COARSE_LOCATION)) return@withContext emptyList()
        val manager = context.getSystemService(LocationManager::class.java)
        val place = runCatching { manager.getProviders(true).mapNotNull { manager.getLastKnownLocation(it) }.maxByOrNull { it.time } }.getOrNull()
            ?: return@withContext emptyList()
        val url = String.format(Locale.ROOT, "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&current=temperature_2m,weather_code" +
            "&daily=weather_code,temperature_2m_min,temperature_2m_max,precipitation_probability_max&timezone=auto&forecast_days=7",
            place.latitude, place.longitude)
        runCatching { Http.text(url).let { listOf(line(it), forecast(it)) } }.onFailure { Log.add("Wetter: ${it.javaClass.simpleName}") }.getOrDefault(emptyList())
    }
}

/** Die Termine der nächsten 7 Tage aus den Kalendern, die am Handy sichtbar sind. */
object Agenda {
    data class Event(val from: Long, val to: Long, val allDay: Boolean, val title: String)       // Millisekunden
    private const val MOST = 25

    /** null: keine Freigabe. */
    fun line(events: List<Event>?, zone: ZoneId = ZoneId.systemDefault()): String {
        if (events == null) return Protocol.line("events", "ok" to false)
        // Ganztägige Termine stehen im Kalender in Weltzeit
        fun seconds(e: Event, at: Long) = if (!e.allDay) at / 1000
            else Instant.ofEpochMilli(at).atZone(ZoneOffset.UTC).toLocalDate().atStartOfDay(zone).toEpochSecond()
        var list = ""
        for (e in events.sortedBy { seconds(it, it.from) }.take(MOST)) {
            val title = Protocol.watchName(e.title).replace('|', '/').take(80).trim().ifEmpty { "Ohne Titel" }
            val next = (if (list.isEmpty()) "" else list + "\n") + "${seconds(e, e.from)}|${seconds(e, e.to)}|${if (e.allDay) 1 else 0}|$title"
            if (Protocol.quote(next).length > Protocol.MAX_LINE - 100) break
            list = next
        }
        return Protocol.line("events", "ok" to true, "list" to list)
    }

    suspend fun load(context: Context): String = withContext(Dispatchers.IO) {
        if (!context.allowed(Manifest.permission.READ_CALENDAR)) return@withContext line(null)
        val now = System.currentTimeMillis()
        val uri = CalendarContract.Instances.CONTENT_URI.buildUpon().let { ContentUris.appendId(it, now); ContentUris.appendId(it, now + 7 * 24 * 3600_000L); it.build() }
        val columns = arrayOf(CalendarContract.Instances.BEGIN, CalendarContract.Instances.END, CalendarContract.Instances.ALL_DAY, CalendarContract.Instances.TITLE)
        val shown = "${CalendarContract.Instances.VISIBLE}=1 AND ifnull(${CalendarContract.Instances.STATUS},0)!=${CalendarContract.Instances.STATUS_CANCELED}" +
            " AND ifnull(${CalendarContract.Instances.SELF_ATTENDEE_STATUS},0)!=${CalendarContract.Attendees.ATTENDEE_STATUS_DECLINED}"
        val events = mutableListOf<Event>()
        runCatching {
            context.contentResolver.query(uri, columns, shown, null, CalendarContract.Instances.BEGIN)?.use { c ->
                while (c.moveToNext() && events.size < 100) events += Event(c.getLong(0), c.getLong(1), c.getInt(2) != 0, c.getString(3).orEmpty())
            }
        }.onFailure { Log.add("Kalender: ${it.javaClass.simpleName}") }
        line(events)
    }
}

object Http {
    fun <T> open(address: String, use: (HttpURLConnection) -> T): T {
        val c = URL(address).openConnection() as HttpURLConnection
        c.connectTimeout = 15_000
        c.readTimeout = 30_000
        c.setRequestProperty("User-Agent", "SmartWatch-App")
        try {
            if (c.responseCode != 200) throw java.io.IOException("Der Server meldet ${c.responseCode}.")
            return use(c)
        } finally { c.disconnect() }
    }
    fun text(address: String) = open(address) {
        val data = it.inputStream.readNBytes(MAX_TEXT + 1)
        if (data.size > MAX_TEXT) throw java.io.IOException("Die Antwort ist zu gross.")
        String(data)
    }
    private const val MAX_TEXT = 4 * 1024 * 1024
}

/** „Handy klingeln lassen“, auch bei Lautlos. Hört nach einer Minute von selbst auf. */
class Finder(private val context: Context) {
    private var player: MediaPlayer? = null
    private val handler = Handler(Looper.getMainLooper())
    private val vibrator = context.getSystemService(VibratorManager::class.java).defaultVibrator

    fun ring(on: Boolean) {
        handler.removeCallbacksAndMessages(null)
        player?.release()
        player = null
        vibrator.cancel()
        if (!on) return
        runCatching {
            player = MediaPlayer().apply {
                setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ALARM).build())
                setDataSource(context, RingtoneManager.getActualDefaultRingtoneUri(context, RingtoneManager.TYPE_RINGTONE) ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM))
                isLooping = true
                prepare()
                start()
            }
        }.onFailure { Log.add("Klingeln: ${it.javaClass.simpleName}") }
        vibrator.vibrate(VibrationEffect.createWaveform(longArrayOf(0, 600, 400), 0))
        handler.postDelayed({ ring(false) }, 60_000)
    }
}
