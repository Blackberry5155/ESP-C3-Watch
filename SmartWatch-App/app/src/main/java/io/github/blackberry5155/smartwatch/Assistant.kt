package io.github.blackberry5155.smartwatch

import android.Manifest
import android.content.Context
import android.content.Intent
import android.media.AudioFormat
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.speech.RecognitionListener
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import kotlinx.coroutines.*

/** Aufträge vom Mikrofon der Uhr: gesprochenen Text aufschreiben oder die Gemini-App fragen. Immer nur einer aufs Mal. */
class Assistant(private val context: Context, private val scope: CoroutineScope, private val ble: BleLink) {
    private var id = -1L
    private var buffer: VoiceBuffer? = null
    private var ask = false
    private var fresh = false
    private var job: Job? = null

    private fun answer(id: Long, status: String, question: String, text: String) {
        val q = Protocol.fit(Protocol.watchText(question), 900)
        ble.send(Protocol.line("ai", "id" to id, "s" to status, "q" to q, "a" to Protocol.fit(Protocol.watchText(text), Protocol.MAX_LINE - 1000)))
    }

    fun stop() { job?.cancel(); buffer = null }
    fun cancel(id: Long) { if (id == this.id) stop() }

    fun voice(id: Long, ask: Boolean, fresh: Boolean, size: Int) {
        stop()
        this.id = id
        this.ask = ask
        this.fresh = fresh
        if (size !in 1..600_000) return answer(id, "fail", "", "Die Aufnahme ist zu lang.")
        if (!context.allowed(Manifest.permission.RECORD_AUDIO)) return answer(id, "fail", "", "In der Handy-App fehlt die Berechtigung fürs Mikrofon.")
        buffer = VoiceBuffer(id, size)
        ble.fast(true)
        ble.send(Protocol.line("vack", "id" to id, "o" to 0))
    }
    fun packet(data: ByteArray) {
        val b = buffer ?: return
        b.add(data)?.let { ble.send(Protocol.line("vack", "id" to b.id, "o" to it)) }
        if (!b.complete || job?.isActive == true) return
        ble.fast(false)
        run(b.id) {
            val pcm = withContext(Dispatchers.Default) { b.pcm() }
            val text = Speech(context).recognize(pcm)
            if (!ask) answer(b.id, "ok", text, text) else gemini(b.id, text)
        }
    }
    fun ask(id: Long, question: String, fresh: Boolean) {
        stop()
        this.id = id
        this.fresh = fresh
        run(id) { gemini(id, question) }
    }
    private fun run(id: Long, work: suspend () -> Unit) {
        job = scope.launch {
            try { work() }
            catch (e: CancellationException) { throw e }
            catch (e: Problem) { answer(id, "fail", "", e.message!!) }
            catch (e: Exception) { Log.add("Auftrag: ${e.javaClass.simpleName}"); answer(id, "fail", "", "Am Handy ist ein Fehler aufgetreten.") }
        }
    }

    private suspend fun gemini(id: Long, question: String) {
        val control = ScreenControl.current ?: throw Problem("Schalte in der Handy-App die Bedienungshilfe ein.")
        if (Phone.locked(context)) {
            answer(id, "note", question, "Bitte das Handy entsperren.")
            withTimeoutOrNull(60_000) { while (Phone.locked(context)) delay(300) } ?: throw Problem("Das Handy ist gesperrt. Entsperre es und frage noch einmal.")
            delay(500)
        }
        answer(id, "note", question, "Gemini denkt nach...")
        val result = control.askGemini(question, fresh)
        answer(id, if (result.ok) "ok" else "fail", question, result.text)
    }
}

class Problem(message: String) : Exception(message)

/** Spracherkennung des Handys, mit der Aufnahme der Uhr statt des eigenen Mikrofons. */
class Speech(private val context: Context) {
    suspend fun recognize(pcm: ByteArray): String {
        var last = SpeechRecognizer.ERROR_CLIENT
        val local = SpeechRecognizer.isOnDeviceRecognitionAvailable(context)
        val tries = buildList { if (local) { add(true to true); add(true to false) }; add(false to false) }
        for ((device, segments) in tries) {
            val (text, error) = withTimeoutOrNull(45_000) { attempt(pcm, device, segments) } ?: ("" to SpeechRecognizer.ERROR_NETWORK_TIMEOUT)
            if (text.isNotBlank()) return text.trim()
            Log.add("Sprache: Fehler $error (Gerät $device, Abschnitte $segments)")
            last = error
            if (error == SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS) break
        }
        throw Problem(when (last) {
            SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS -> "Öffne einmal kurz die SmartWatch-App am Handy und versuche es noch einmal."
            SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED, SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE -> "Lade in der Handy-App die deutsche Sprache herunter."
            0, SpeechRecognizer.ERROR_NO_MATCH, SpeechRecognizer.ERROR_SPEECH_TIMEOUT -> "Ich habe nichts verstanden."
            else -> "Die Spracherkennung am Handy meldet Fehler $last."
        })
    }

    private suspend fun attempt(pcm: ByteArray, device: Boolean, segments: Boolean): Pair<String, Int> = coroutineScope {
        val done = CompletableDeferred<Pair<String, Int>>()
        val parts = mutableListOf<String>()
        val pipe = ParcelFileDescriptor.createPipe()
        val recognizer = if (device) SpeechRecognizer.createOnDeviceSpeechRecognizer(context) else SpeechRecognizer.createSpeechRecognizer(context)
        fun first(b: Bundle?) = b?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)?.firstOrNull().orEmpty()
        recognizer.setRecognitionListener(object : RecognitionListener {
            override fun onResults(results: Bundle?) { parts += first(results); done.complete(parts.joinToString(" ") to 0) }
            override fun onSegmentResults(results: Bundle) { parts += first(results) }
            override fun onEndOfSegmentedSession() { done.complete(parts.joinToString(" ") to 0) }
            override fun onError(error: Int) { done.complete(parts.joinToString(" ") to error) }
            override fun onReadyForSpeech(params: Bundle?) = Unit
            override fun onBeginningOfSpeech() = Unit
            override fun onRmsChanged(rms: Float) = Unit
            override fun onBufferReceived(b: ByteArray?) = Unit
            override fun onEndOfSpeech() = Unit
            override fun onPartialResults(partial: Bundle?) = Unit
            override fun onEvent(type: Int, params: Bundle?) = Unit
        })
        val writer = launch(Dispatchers.IO) {
            runCatching { ParcelFileDescriptor.AutoCloseOutputStream(pipe[1]).use { it.write(pcm); it.write(ByteArray(RATE)) } }     // am Ende 0,5 s Stille
            Unit
        }
        try {
            recognizer.startListening(intent().apply {
                putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE, pipe[0])
                putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_CHANNEL_COUNT, 1)
                putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_ENCODING, AudioFormat.ENCODING_PCM_16BIT)
                putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_SAMPLING_RATE, RATE)
                if (segments) putExtra(RecognizerIntent.EXTRA_SEGMENTED_SESSION, RecognizerIntent.EXTRA_AUDIO_SOURCE)
            })
            done.await()
        } finally {
            recognizer.destroy()
            pipe[0].close()                       // beendet auch einen hängenden Schreiber
            writer.cancel()
        }
    }

    fun download() {
        if (!SpeechRecognizer.isOnDeviceRecognitionAvailable(context)) { Hub.toast("Dieses Handy erkennt Sprache nur über das Internet"); return }
        val r = SpeechRecognizer.createOnDeviceSpeechRecognizer(context)
        r.triggerModelDownload(intent())
        Hub.toast("Deutsch wird geladen, falls es noch fehlt")
    }

    companion object {
        private const val RATE = 16000
        private fun intent() = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE, "de-DE")
    }
}
