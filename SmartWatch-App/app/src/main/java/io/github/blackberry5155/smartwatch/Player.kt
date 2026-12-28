package io.github.blackberry5155.smartwatch

import android.app.*
import android.content.*
import android.content.pm.ServiceInfo
import android.media.*
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.os.IBinder
import android.os.PowerManager
import kotlinx.coroutines.flow.MutableStateFlow
import java.io.File

/**
 * Spielt Musik von der SD-Karte der Uhr am Handy ab, also auch über dessen Kopfhörer.
 * Über die MediaSession steuern sie Android, die Tasten am Kopfhörer und die App Musik der Uhr.
 */
class Player(private val context: Context) {
    data class State(val title: String, val playing: Boolean)
    val state = MutableStateFlow<State?>(null)      // null: nichts geladen
    var file: File? = null; private set
    private var media: MediaPlayer? = null
    private var session: MediaSession? = null
    private val audio = context.getSystemService(AudioManager::class.java)
    private val music = AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build()
    private var resume = false                   // nur kurz unterbrochen, etwa von einem Anruf
    private val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(music).setOnAudioFocusChangeListener { change ->
        when (change) {
            AudioManager.AUDIOFOCUS_GAIN -> if (resume) go()
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> { val was = state.value?.playing == true; pause(); resume = was }
            AudioManager.AUDIOFOCUS_LOSS -> pause()
        }
    }.build()
    private val unplugged = object : BroadcastReceiver() { override fun onReceive(c: Context, i: Intent) = pause() }     // Kopfhörer weg: nicht laut weiterspielen

    /** Wirft [Problem], wenn das Handy die Datei nicht abspielen kann. */
    fun play(file: File, title: String) {
        stop()
        val m = MediaPlayer()
        try {
            m.setAudioAttributes(music)
            m.setWakeMode(context, PowerManager.PARTIAL_WAKE_LOCK)
            m.setDataSource(file.path)
            m.prepare()                           // liegt auf dem Handy, das geht sofort
        } catch (e: Exception) { m.release(); throw Problem("Das Handy kann diese Datei nicht abspielen.") }
        m.setOnCompletionListener { stop() }
        m.setOnErrorListener { _, _, _ -> stop(); true }
        media = m
        this.file = file
        session = MediaSession(context, "SmartWatch").apply {
            setMetadata(MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_TITLE, title).putString(MediaMetadata.METADATA_KEY_ARTIST, "Von der Uhr")
                .putLong(MediaMetadata.METADATA_KEY_DURATION, m.duration.toLong()).build())
            setCallback(object : MediaSession.Callback() {
                override fun onPlay() = go()
                override fun onPause() = pause()
                override fun onStop() = stop()
                override fun onSeekTo(ms: Long) { media?.seekTo(ms, MediaPlayer.SEEK_CLOSEST_SYNC); report() }
            })
            isActive = true
        }
        context.registerReceiver(unplugged, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY), Context.RECEIVER_NOT_EXPORTED)
        state.value = State(title, false)
        go()
        runCatching { context.startForegroundService(Intent(context, PlayerService::class.java)) }.onFailure { Log.add("Musik: ${it.javaClass.simpleName}") }
    }
    fun go() {
        val m = media ?: return
        resume = false
        if (audio.requestAudioFocus(focus) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) { Hub.toast("Der Ton ist gerade belegt."); return }
        m.start()
        report()
    }
    fun pause() { resume = false; media?.takeIf { it.isPlaying }?.pause() ?: return; report() }
    fun toggle() = if (state.value?.playing == true) pause() else go()
    fun stop() {
        val m = media ?: return
        media = null
        file = null
        resume = false
        context.unregisterReceiver(unplugged)
        m.release()
        audio.abandonAudioFocusRequest(focus)
        session?.release()
        session = null
        state.value = null
        PlayerService.current?.stopSelf()
    }
    private fun report() {
        val m = media ?: return
        state.value = state.value?.copy(playing = m.isPlaying)
        session?.setPlaybackState(PlaybackState.Builder()
            .setActions(PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or PlaybackState.ACTION_PLAY_PAUSE or PlaybackState.ACTION_STOP or PlaybackState.ACTION_SEEK_TO)
            .setState(if (m.isPlaying) PlaybackState.STATE_PLAYING else PlaybackState.STATE_PAUSED, m.currentPosition.toLong(), 1f).build())
    }
    /** Android zeichnet daraus die Musiksteuerung in den Benachrichtigungen. */
    fun notification(): Notification {
        context.getSystemService(NotificationManager::class.java).createNotificationChannel(NotificationChannel("musik", "Musik von der Uhr", NotificationManager.IMPORTANCE_LOW))
        return Notification.Builder(context, "musik").setSmallIcon(R.drawable.ic_app_music).setContentTitle(state.value?.title ?: "Musik").setContentText("Von der Uhr")
            .setStyle(Notification.MediaStyle().apply { session?.let { setMediaSession(it.sessionToken) } })
            .setContentIntent(PendingIntent.getActivity(context, 0, Intent(context, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)).build()
    }
}

/** Damit die Musik weiterläuft, wenn die App zu ist. */
class PlayerService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null
    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // Zuerst immer melden: Android beendet die App, wenn ein so gestarteter Dienst das nicht tut
        runCatching { startForeground(2, Hub.player.notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK) }.onFailure { Log.add("Musik: ${it.javaClass.simpleName}") }
        if (Hub.player.state.value == null) stopSelf() else current = this
        return START_NOT_STICKY
    }
    override fun onDestroy() { if (current === this) current = null; super.onDestroy() }
    companion object { var current: PlayerService? = null; private set }
}
