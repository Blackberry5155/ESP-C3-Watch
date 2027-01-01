package io.github.blackberry5155.smartwatch

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.*
import android.content.*
import android.graphics.Bitmap
import android.graphics.RectF
import android.net.Uri
import android.os.Bundle
import android.os.ParcelUuid
import android.os.PowerManager
import android.provider.OpenableColumns
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.*
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

data class Found(val address: String, val name: String, val signal: Int)
private val NEARBY = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.BLUETOOTH_ADVERTISE)
data class Step(val title: String, val why: String, val done: Boolean, val special: Boolean = false, val act: () -> Unit)

class MainActivity : ComponentActivity() {
    private var steps by mutableStateOf(emptyList<Step>())
    private var found by mutableStateOf<List<Found>?>(null)      // null: keine Suche
    private var asked = false

    private val permission = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
        // Zweimal abgelehnt: Android fragt nicht mehr, dann bleibt nur die Einstellungsseite
        if (result.isNotEmpty() && result.values.none { it } && result.keys.none { shouldShowRequestPermissionRationale(it) } && asked) appInfo()
        asked = true
        WatchService.start(this)
        refresh()
        Hub.scope.launch { Hub.permitted() }
    }
    private val file = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) Firmware.install(fileName(uri)) {
            contentResolver.openInputStream(uri)?.use { it.readNBytes(32 * 1024 * 1024) } ?: throw Problem("Die Datei lässt sich nicht lesen.")
        }
    }
    private val upload = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) Hub.files.upload(displayName(uri) ?: "Datei") {
            val data = contentResolver.openInputStream(uri)?.use { it.readNBytes(WatchFiles.MAX_UPLOAD + 1) } ?: throw Problem("Die Datei lässt sich nicht lesen.")
            if (data.size > WatchFiles.MAX_UPLOAD) throw Problem("Die Datei ist zu gross für Bluetooth. Nimm dafür die SD-Karte heraus.")
            data
        }
    }
    private var backup by mutableStateOf<Backup.Content?>(null)
    private var saving by mutableStateOf(false)
    private val saveBackup = registerForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        if (uri != null) backupJob("Gesichert") {
            // "wt": eine längere alte Datei ganz ersetzen
            contentResolver.openOutputStream(uri, "wt")?.use { it.write(Hub.backup.write().toByteArray()) } ?: throw Problem("Die Datei lässt sich nicht schreiben.")
        }
    }
    private val openBackup = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) backupJob(null) {
            val data = contentResolver.openInputStream(uri)?.use { it.readNBytes(MAX_BACKUP + 1) } ?: throw Problem("Die Datei lässt sich nicht lesen.")
            if (data.size > MAX_BACKUP) throw Problem("Die Datei ist zu gross für eine Sicherung.")
            val content = Hub.backup.read(String(data))
            withContext(Dispatchers.Main) { backup = content }
        }
    }
    private fun restore() {
        val content = backup ?: return
        backup = null
        lifecycleScope.launch {
            try {
                Hub.restore(content)
                ownPictures = Hub.pictures.own()
                recreate()                            // zeigt auch die Einstellungen der App neu an
                Hub.toast("Wiederhergestellt")
            } catch (e: Exception) { Hub.toast(e.message ?: "Das hat nicht geklappt.") }
        }
    }
    private fun backupJob(done: String?, work: suspend () -> Unit) {
        saving = true
        lifecycleScope.launch {
            try { withContext(Dispatchers.IO) { work() }; done?.let(Hub::toast) }
            catch (e: kotlinx.coroutines.CancellationException) { throw e }
            catch (e: Exception) { Log.add("Sicherung: ${e.javaClass.simpleName}"); Hub.toast((e as? Problem)?.message ?: "Das hat nicht geklappt.") }
            finally { saving = false }
        }
    }
    private var photo by mutableStateOf<Bitmap?>(null)
    private var ownPictures by mutableStateOf(emptyList<String>())
    private val pickPhoto = registerForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri != null) lifecycleScope.launch {
            try { photo = withContext(Dispatchers.IO) { Hub.pictures.open(uri) } } catch (e: Problem) { Hub.toast(e.message!!) }
        }
    }
    private fun crop(area: RectF) {
        val from = photo ?: return
        photo = null
        lifecycleScope.launch {
            try {
                val id = withContext(Dispatchers.IO) { Hub.pictures.add(from, area) }
                ownPictures = Hub.pictures.own()
                Hub.custom.change { it.copy(bg = id) }
            } catch (e: Exception) { Hub.toast(e.message ?: "Das Bild liess sich nicht speichern.") }
        }
    }
    private fun removePicture(id: String) {
        Hub.custom.change { if (it.bg == id) it.copy(bg = "") else it }
        Hub.pictures.remove(id)
        ownPictures = Hub.pictures.own()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        ownPictures = Hub.pictures.own()
        setContent {
            val watch by Hub.watch.collectAsState()
            val outbox by Hub.outbox.items.collectAsState()
            val firmware by Firmware.state.collectAsState()
            val look by Hub.custom.state.collectAsState()
            val lock by Hub.lock.state.collectAsState()
            val files by Hub.files.state.collectAsState()
            val nav by Hub.navigator.state.collectAsState()
            val music by Hub.player.state.collectAsState()
            val speech by Hub.speech.state.collectAsState()
            val update by AppUpdate.state.collectAsState()
            var releases by remember { mutableStateOf<Result<Firmware.Releases>?>(null) }
            val scope = rememberCoroutineScope()
            fun load() { releases = null; scope.launch { releases = runCatching { Firmware.releases() } } }
            LaunchedEffect(Unit) { load() }
            var apps by remember { mutableStateOf(emptyList<AppSwitch>()) }
            fun loadApps() {
                apps = Hub.messages.run { knownApps.map { AppSwitch(it, label(it), enabled(it)) }.sortedBy { it.name.lowercase() } }
            }
            LaunchedEffect(steps) { loadApps() }
            var quiet by remember { mutableStateOf(Hub.settings.getBoolean("dnd", true)) }
            var branch by remember { mutableStateOf(Hub.settings.getString("branch", null) ?: Firmware.MAIN) }
            SmartWatchTheme {
                Main(
                    WatchPage(watch, steps, found, outbox, installed(GADGETBRIDGE), ::search, ::stopSearch, ::pick, Hub::find, Hub.outbox::remove, Hub::pairAgain,
                        LockPage(lock, look.look?.lockWake == true, Hub.lock::setPin, Hub.lock::removePin, Hub.lock::setLost) { on -> Hub.custom.change { it.copy(lockWake = on) } }, look.look?.goal ?: 10000,
                        FilesPage(files, music, { upload.launch(arrayOf("*/*")) }, Hub.player::toggle, Hub.player::stop, Hub.files), NavPage(nav, Hub.navigator, watch.asleep)),
                    LookPage(watch, look, ownPictures, { withContext(Dispatchers.IO) { Hub.pictures.bitmap(it) } }, Hub.custom::change,
                        { pickPhoto.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)) }, ::removePicture, photo, ::crop, { photo = null }),
                    UpdatePage(watch, firmware, releases?.map { it.watch }, releases?.getOrNull()?.branches.orEmpty(), branch,
                        { branch = it; Hub.settings.edit().putString("branch", it).apply() }, ::load,
                        { r -> Firmware.install(r.version + r.branch?.let { " ($it)" }.orEmpty()) { Firmware.download(r, progress = it) } },
                        { file.launch(arrayOf("*/*")) }, Firmware::cancel, { Firmware.state.value = Firmware.State.Idle },
                        AppPage(BuildConfig.VERSION_NAME, update, releases?.getOrNull()?.app, { AppUpdate.install(this, it) }, { AppUpdate.cancel(this) },
                            { AppUpdate.state.value = Firmware.State.Idle })),
                    SettingsPage(watch, steps, apps, { pkg, on -> Hub.messages.enable(pkg, on); loadApps() }, quiet,
                        { quiet = it; Hub.settings.edit().putBoolean("dnd", it).apply() }, SpeechCard(speech, Hub.speech::start, Hub.speech::close, ::speechSettings), ::shareLog,
                        { WatchService.stop(this); Hub.pair(null) }, ::appInfo,
                        BackupPage(backup, saving, { saveBackup.launch("SmartWatch-Sicherung-${java.time.LocalDate.now()}.json") }, { openBackup.launch(arrayOf("*/*")) }, ::restore) { backup = null })
                )
            }
        }
    }
    override fun onResume() {
        super.onResume()
        WatchService.start(this)
        Hub.ble.visible(true)                     // wer die App öffnet, will die Uhr jetzt sehen
        refresh()
    }
    override fun onStop() { stopSearch(); Hub.ble.visible(false); super.onStop() }

    private fun refresh() {
        fun all(vararg p: String) = p.all(::allowed)
        fun ask(vararg p: String): () -> Unit = { asked = p.any(::shouldShowRequestPermissionRationale) || asked; permission.launch(arrayOf(*p)) }
        fun open(action: String): () -> Unit = { startActivity(Intent(action)) }
        val bluetooth = NEARBY
        val phone = arrayOf(Manifest.permission.READ_PHONE_STATE, Manifest.permission.READ_CALL_LOG, Manifest.permission.ANSWER_PHONE_CALLS)
        val place = arrayOf(Manifest.permission.ACCESS_COARSE_LOCATION, Manifest.permission.ACCESS_FINE_LOCATION)
        val listeners = Settings.Secure.getString(contentResolver, "enabled_notification_listeners").orEmpty()
        steps = listOf(
            Step("Bluetooth", "Verbindet das Handy mit der Uhr und weckt sie bei Anrufen.", all(*bluetooth), act = ask(*bluetooth)),
            Step("Hinweis im Hintergrund", "Zeigt, ob die Uhr verbunden ist.", all(Manifest.permission.POST_NOTIFICATIONS), act = ask(Manifest.permission.POST_NOTIFICATIONS)),
            Step("Zugriff auf Mitteilungen", "Bringt Nachrichten und Musik auf die Uhr.", listeners.contains(packageName), true, open(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)),
            Step("Bedienungshilfe", "Damit sendet die App neue Nachrichten in WhatsApp und Signal, fragt die Gemini-App und löst die Kamera aus. Sie liest den Bildschirm nur, während ein Auftrag von der Uhr läuft.",
                ScreenControl.current != null, true, open(Settings.ACTION_ACCESSIBILITY_SETTINGS)),
            Step("Kontakte", "Zeigt auf der Uhr alle Leute mit WhatsApp oder Signal.", all(Manifest.permission.READ_CONTACTS), act = ask(Manifest.permission.READ_CONTACTS)),
            Step("Kalender", "Zeigt auf der Uhr die Termine der nächsten 7 Tage.", all(Manifest.permission.READ_CALENDAR), act = ask(Manifest.permission.READ_CALENDAR)),
            Step("Telefon", "Zeigt Anrufe und nimmt sie von der Uhr aus an.", all(*phone), act = ask(*phone)),
            Step("Mikrofon", "Nötig, damit das Handy die Aufnahme der Uhr in Text umwandeln darf.", all(Manifest.permission.RECORD_AUDIO), act = ask(Manifest.permission.RECORD_AUDIO)),
            Step("Genauer Standort", "Für Navigation, Karte, Tacho und Wetter.", allowed(Manifest.permission.ACCESS_FINE_LOCATION), act = ask(*place)),
            Step("Ohne Akku-Beschränkung", "Sonst trennt Android die Uhr nach einer Weile.",
                getSystemService(PowerManager::class.java).isIgnoringBatteryOptimizations(packageName)) {
                @SuppressLint("BatteryLife")
                val i = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName"))
                startActivity(i)
            }
        )
    }
    private fun appInfo() = startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:$packageName")))
    private fun speechSettings() {
        for (action in listOf(Settings.ACTION_VOICE_INPUT_SETTINGS, Settings.ACTION_SETTINGS)) if (runCatching { startActivity(Intent(action)) }.isSuccess) return
    }
    private fun installed(pkg: String) = runCatching { packageManager.getPackageInfo(pkg, 0) }.isSuccess

    // ---------- Uhr suchen ----------
    private val scan = object : ScanCallback() {
        override fun onScanResult(type: Int, r: ScanResult) {
            val name = r.scanRecord?.deviceName ?: return
            if (!name.startsWith("Bangle.js")) return
            found = (found ?: return).filter { it.address != r.device.address }.plus(Found(r.device.address, name, r.rssi)).sortedByDescending { it.signal }
        }
        override fun onScanFailed(error: Int) { Log.add("Suche: Fehler $error"); found = null }
    }
    @SuppressLint("MissingPermission")
    private fun search() {
        if (!allowed(Manifest.permission.BLUETOOTH_SCAN) || !allowed(Manifest.permission.BLUETOOTH_CONNECT))
            return permission.launch(NEARBY)
        val adapter = getSystemService(BluetoothManager::class.java).adapter
        if (adapter?.isEnabled != true) return startActivity(Intent(android.bluetooth.BluetoothAdapter.ACTION_REQUEST_ENABLE))
        stopSearch()
        found = emptyList()
        adapter.bluetoothLeScanner?.startScan(listOf(ScanFilter.Builder().setServiceUuid(ParcelUuid(BleLink.UART)).build()),
            ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scan)
    }
    @SuppressLint("MissingPermission")
    private fun stopSearch() {
        if (found == null) return
        found = null
        runCatching { getSystemService(BluetoothManager::class.java).adapter?.bluetoothLeScanner?.stopScan(scan) }
    }
    private fun pick(address: String) { stopSearch(); Hub.pair(address) }

    private fun displayName(uri: Uri) = contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
    private fun fileName(uri: Uri) = displayName(uri).let { Protocol.watchName(it).ifEmpty { "Eigene Datei" }.take(40) }
    private fun shareLog() = startActivity(Intent.createChooser(
        Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, "SmartWatch-App ${BuildConfig.VERSION_NAME}\n" + Log.text()), "Protokoll teilen"))

    private companion object {
        const val MAX_BACKUP = 40 * 1024 * 1024
        const val GADGETBRIDGE = "nodomain.freeyourgadget.gadgetbridge"
    }
}
