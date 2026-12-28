package io.github.blackberry5155.smartwatch

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.speech.ModelDownloadListener
import android.speech.RecognitionSupport
import android.speech.RecognitionSupportCallback
import android.speech.SpeechRecognizer
import kotlinx.coroutines.*
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow

/** Lädt das deutsche Sprachpaket der Spracherkennung und zeigt, was daraus wird. */
class SpeechPack(private val scope: CoroutineScope, private val wait: Long = 30_000, private val engine: () -> Engine) {
    class Languages(val installed: List<String>, val pending: List<String>, val supported: List<String>)
    sealed interface Event {
        data class Progress(val percent: Int) : Event
        data object Scheduled : Event
        data object Success : Event
        data class Error(val code: Int) : Event
    }
    interface Engine {
        val problem: String?                      // darum geht es auf diesem Handy gar nicht
        suspend fun languages(): Languages?       // null: das Handy sagt es nicht
        fun download(language: String, event: (Event) -> Unit)
        fun close()
    }

    val state = MutableStateFlow<Firmware.State>(Firmware.State.Idle)
    private var job: Job? = null

    fun close() { job?.cancel(); state.value = Firmware.State.Idle }
    fun start() {
        if (job?.isActive == true) return
        state.value = Firmware.State.Busy("Sprachpaket wird gesucht", null)
        job = scope.launch {
            state.value = try { load() } catch (e: CancellationException) { throw e } catch (e: Exception) {
                Log.add("Sprachpaket: ${e.javaClass.simpleName}")
                fail()
            }
        }
    }

    private suspend fun load(): Firmware.State {
        val e = engine()
        try {
            e.problem?.let { return Firmware.State.Done(false, it) }
            val have = e.languages()
            Log.add("Sprachpaket: " + (have?.run { "da ${installed.german()}, unterwegs ${pending.german()}, möglich ${supported.german()}" } ?: "keine Auskunft"))
            if (have?.installed?.german()?.isNotEmpty() == true) return Firmware.State.Done(true, READY)
            val language = have?.run { (pending + supported).german() }?.let { all -> all.firstOrNull { it == "de-DE" } ?: all.firstOrNull() } ?: "de-DE"
            state.value = Firmware.State.Busy("Warte auf das Handy. Fragt es nach, bestätige den Download.", null)
            val events = Channel<Event>(Channel.UNLIMITED)
            e.download(language) { events.trySend(it) }
            while (true) when (val event = withTimeoutOrNull(wait) { events.receive() }) {
                is Event.Progress -> state.value = Firmware.State.Busy("Deutsch wird geladen", event.percent.coerceIn(0, 100) / 100f)
                Event.Success -> return Firmware.State.Done(true, READY)
                Event.Scheduled -> return Firmware.State.Done(true, LATER)
                else -> {                         // Fehler oder Stille: nachsehen, ob es trotzdem geht
                    val code = (event as? Event.Error)?.code
                    Log.add("Sprachpaket: " + (code?.let { "Fehler $it" } ?: "keine Antwort"))
                    val now = e.languages()
                    if (now?.installed?.german()?.isNotEmpty() == true) return Firmware.State.Done(true, READY)
                    if (now?.pending?.german()?.isNotEmpty() == true || code == SpeechRecognizer.ERROR_CANNOT_LISTEN_TO_DOWNLOAD_EVENTS) return Firmware.State.Done(true, LATER)
                    return fail(code)
                }
            }
        } finally { e.close() }
    }
    private fun fail(code: Int? = null) = Firmware.State.Done(false, when (code) {
        SpeechRecognizer.ERROR_NETWORK, SpeechRecognizer.ERROR_NETWORK_TIMEOUT -> "Das Handy hat gerade kein Internet."
        SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS -> MICROPHONE
        else -> "Das Handy lädt das Sprachpaket nicht über diese App" + (code?.let { " (Fehler $it)" } ?: "") + ". Lade Deutsch in den Spracheinstellungen des Handys."
    })
    private fun List<String>.german() = map { it.replace('_', '-') }.filter { it == "de" || it.startsWith("de-") }

    /** Die Spracherkennung von Android. Muss auf dem Haupt-Thread laufen. */
    class Android(private val context: Context) : Engine {
        private val recognizer by lazy { SpeechRecognizer.createOnDeviceSpeechRecognizer(context) }
        private var used = false
        override val problem get() = when {
            !SpeechRecognizer.isOnDeviceRecognitionAvailable(context) -> "Dieses Handy erkennt Sprache nur über das Internet. Ein Sprachpaket braucht es dafür nicht."
            context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED -> MICROPHONE
            else -> null
        }
        override suspend fun languages(): Languages? {
            val answer = CompletableDeferred<Languages?>()
            used = true
            recognizer.checkRecognitionSupport(Speech.intent("de-DE"), context.mainExecutor, object : RecognitionSupportCallback {
                override fun onSupportResult(s: RecognitionSupport) { answer.complete(Languages(s.installedOnDeviceLanguages, s.pendingOnDeviceLanguages, s.supportedOnDeviceLanguages)) }
                override fun onError(error: Int) { Log.add("Sprachpaket: Auskunft Fehler $error"); answer.complete(null) }
            })
            return withTimeoutOrNull(8_000) { answer.await() }
        }
        override fun download(language: String, event: (Event) -> Unit) {
            used = true
            // Rückmeldungen gibt es erst ab Android 14
            if (Build.VERSION.SDK_INT < 34) return recognizer.triggerModelDownload(Speech.intent(language))
            recognizer.triggerModelDownload(Speech.intent(language), context.mainExecutor, object : ModelDownloadListener {
                override fun onProgress(percent: Int) = event(Event.Progress(percent))
                override fun onSuccess() = event(Event.Success)
                override fun onScheduled() = event(Event.Scheduled)
                override fun onError(error: Int) = event(Event.Error(error))
            })
        }
        override fun close() { if (used) recognizer.destroy() }
    }

    companion object {
        const val READY = "Deutsch ist installiert. Die Spracherkennung geht auch ohne Internet."
        const val LATER = "Das Handy lädt Deutsch im Hintergrund, manchmal erst im WLAN. Bis dahin geht es über das Internet."
        const val MICROPHONE = "Erlaube zuerst oben unter Freigaben das Mikrofon."
    }
}
