package io.github.blackberry5155.smartwatch

import android.app.PendingIntent
import android.content.*
import android.content.pm.PackageInstaller
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow

/** Neue Version dieser App von GitHub. Android fragt vor dem Installieren und nimmt nur Dateien mit demselben Schlüssel an. */
object AppUpdate {
    private const val MAX = 60 * 1024 * 1024
    val state = MutableStateFlow<Firmware.State>(Firmware.State.Idle)
    private var job: Job? = null
    private var session = 0

    fun install(context: Context, r: Firmware.Release) {
        if (job?.isActive == true) return
        val app = context.applicationContext
        job = Hub.scope.launch {
            state.value = Firmware.State.Busy("Die App wird geladen", null)
            try {
                withContext(Dispatchers.IO) {
                    val apk = Firmware.download(r, MAX) { state.value = Firmware.State.Busy("Die App wird geladen", it) }
                    ensureActive()
                    state.value = Firmware.State.Busy("Bitte am Handy bestätigen", null)
                    hand(app, apk)
                }
            } catch (e: CancellationException) {
                state.value = Firmware.State.Idle
            } catch (e: Exception) {
                Log.add("App-Update: ${e.message}")
                state.value = Firmware.State.Done(false, (e as? Problem)?.message ?: "Android hat die Datei nicht angenommen.")
            }
        }
    }
    fun cancel(context: Context) {
        job?.cancel()
        val open = session
        session = 0
        if (open != 0) runCatching { context.packageManager.packageInstaller.abandonSession(open) }
        state.value = Firmware.State.Idle
    }

    private fun hand(app: Context, apk: ByteArray) {
        val installer = app.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
        params.setAppPackageName(app.packageName)
        params.setSize(apk.size.toLong())
        val id = installer.createSession(params)
        session = id
        try {
            installer.openSession(id).use { s ->
                s.openWrite("app.apk", 0, apk.size.toLong()).use { it.write(apk); s.fsync(it) }
                // Android trägt das Ergebnis in den Intent ein, darum MUTABLE
                s.commit(PendingIntent.getBroadcast(app, id, Intent(app, Result::class.java),
                    PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE).intentSender)
            }
        } catch (e: Exception) { runCatching { installer.abandonSession(id) }; throw e }
    }

    /** Antwort von Android. Nach Erfolg startet die App neu, BootReceiver verbindet die Uhr wieder. */
    class Result : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, 0) != session) return      // abgebrochen
            when (val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
                PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                    val ask = intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java) ?: return
                    runCatching { context.startActivity(ask.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
                        .onFailure { state.value = Firmware.State.Done(false, "Die Frage von Android liess sich nicht öffnen.") }
                }
                PackageInstaller.STATUS_SUCCESS -> state.value = Firmware.State.Done(true, "Fertig. Die App ist aktuell.")
                else -> {
                    Log.add("App-Update: Status $status ${intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE).orEmpty()}")
                    state.value = Firmware.State.Done(false, when (status) {
                        PackageInstaller.STATUS_FAILURE_ABORTED -> "Nicht installiert, weil es nicht bestätigt wurde."
                        PackageInstaller.STATUS_FAILURE_BLOCKED -> "Android hat die Installation blockiert."
                        PackageInstaller.STATUS_FAILURE_CONFLICT -> "Die neue App hat einen anderen Schlüssel und lässt sich nicht darüber installieren."
                        PackageInstaller.STATUS_FAILURE_STORAGE -> "Das Handy hat zu wenig freien Speicher."
                        else -> "Android hat die App nicht installiert (Fehler $status)."
                    })
                }
            }
        }
    }
}
